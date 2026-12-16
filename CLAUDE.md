# ZeroPayVR – project instructions

Unreal Engine 5.9 VR project (PCVR + Meta Quest, EOS multiplayer, UGC mods). Before any migration, upgrade or
audit work, read `Docs/UE5.9_Migration_ProjectRules.md`. The details live there; this file holds only the permanent rules.

## /Game/NEW is legacy content (permanent rule)

- Everything under `/Game/NEW/` (`Content/NEW/`), in any subfolder and any capitalisation, is legacy conversion source
  material. It is not expected to compile, validate or function.
- Exclude it completely from Blueprint compilation audits, error/warning statistics and repair work.
- Never repair, delete, move or resave these assets without the user's explicit authorisation.
- Keep references from active assets to useful resources in it (meshes, sounds, textures).
- Keep the existing `DirectoriesToNeverCook` entries in `Config/DefaultGame.ini`.
- If an active asset has a genuine broken dependency on a legacy asset, report it against the active asset.

## Base game and server packaging exclusions (permanent rule)

- Every base game and dedicated server build (Windows, Linux, Android) must exclude `/Game/NEW` and
  `/Game/ZeroPayMods`, and all their descendants, from cooking and from the packaged containers. Both are
  listed in `DirectoriesToNeverCook` in `Config/DefaultGame.ini`. Keep those entries, and never remove them to
  make a cook succeed.
- `/Game/ZeroPayMods` (`Content/ZeroPayMods/`) holds UGC mods. They are cooked and distributed separately
  through the ZeroPay mod packaging pipeline. Do not confuse it with the `/ZeroPayMod/` plugin mount point
  (`Plugins/ZeroPayMod/Content`), which holds core gameplay assets and must be cooked normally.
- After each package, verify the actual pak/container contents, not just the configuration.
- Report any active base-game asset that depends on excluded content. Never silently include excluded content.
- These exclusions do not apply to UGC cooks the user explicitly requests as standalone operations.

## Packaging (validated UE 5.9 builds, 2026-12-16)

- Use the project-root scripts: `WindowsCookInConsole.bat`, `LinuxServerCookInConsole.bat` (+ manual
  `DeployLinuxServer.sh`), `Quest3CookInConsole.bat`. Toolchains, commands and outputs are in
  `Docs/UE5.9_Migration_Packaging.md`.
- Every Android/Quest cook must pass
  `-AdditionalCookerOptions=-PACKAGE=/ZeroPayMod/Oculus/GameInstanceSupport/BP_ZP_GameInstance_OVR_r1` (soft-loaded
  Meta → EOS game instance). Never add it to Windows or Linux builds.
- Never deploy, install or uninstall automatically. Update Quest with `adb install -r`; never run UAT's generated
  `Install_*.bat`/`Uninstall_*.bat` (they wipe app data).
- The Linux server is deployed only to `I:\GameDev\ZP_Bin_LinuxServer\LinuxServer` (VM share `/media/sf_LinuxServer`),
  keeping `ServerSample.json` and `ZeroPayVR/Saved/Config`.

## Plugins and architecture

- `Plugins/VRExpansionPlugin` carries ZeroPay-specific changes (VRSliderComponent progress events, marked
  `// ZeroPay`). Re-apply them on every VRE upgrade; see the project rules doc for the full list.
- Keep the existing VR character movement and the current (non-Iris) replication architecture unless the user
  explicitly says otherwise. Do not migrate movement to Mover.
- The EOS SDK binaries (`EIKSDK/{Bin,Include,Lib,Tools}`) and `Plugins/MetaXRPlatform` are deliberately kept out of
  git for licensing reasons. Never stage them. Their restore procedure is in `Docs/UE5.9_Migration_ThirdParty.md`.
- `Plugins/MetaXRPlatform` carries two ZeroPay patches: the Windows-only telemetry crash workaround
  (`ZEROPAY_DISABLE_OVR_UNIFIED_TELEMETRY`) and no Meta Platform subsystem on Windows
  (`ZEROPAY_DISABLE_OVR_SUBSYSTEM_ON_WINDOWS`; Quest only). Re-apply both after restoring or upgrading the plugin.
- `Plugins/EOSIntegrationKit` carries ZeroPay crash guards (voice `Objects` array, `GetUserUniqueID`,
  `FindSessionByID`). Re-apply them on any EIK upgrade. Details: `Docs/UnrealEngine_Customisations.md`.
- UGC mods cooked with UE 5.5 must be recooked with UE 5.9 before redistribution.
- Never modify the engine (`X:\UE5.9`, clean `5.9.0-release`). Every engine or third-party plugin customisation, past
  and present, is recorded in `Docs/UnrealEngine_Customisations.md`; keep it up to date.
- Never print or commit new credentials. `zeropayvr.keystore` and some keys in `Config/*.ini` are already tracked;
  do not rotate, remove or rewrite history without the user's explicit instruction.
