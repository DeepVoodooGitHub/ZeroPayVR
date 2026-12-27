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

- Use the project-root scripts: `WindowsCookInConsole.bat`, `LinuxServerCookInConsole.bat` (deploys automatically
  via `DeployLinuxServer.sh` after a successful build), `Quest3CookInConsole.bat`. Toolchains, commands and outputs are in
  `Docs/UE5.9_Migration_Packaging.md`.
- Every Android/Quest cook must pass
  `-AdditionalCookerOptions=-PACKAGE=/ZeroPayMod/Oculus/GameInstanceSupport/BP_ZP_GameInstance_OVR_r1` (soft-loaded
  Meta → EOS game instance). Never add it to Windows or Linux builds.
- Never deploy, install or uninstall automatically, except the Linux server below. Update Quest with `adb install -r`; never run UAT's generated
  `Install_*.bat`/`Uninstall_*.bat` (they wipe app data).
- The Linux server is deployed only to `I:\GameDev\ZP_Bin_LinuxServer\LinuxServer` (VM share `/media/sf_LinuxServer`),
  keeping `ServerSample.json`, `ZeroPayVR/Saved/Config` and downloaded mods. User rule (2026-12-27): after every
  successful Linux server build, the build is copied there at once, replacing the live files without prompting
  (`LinuxServerCookInConsole.bat` runs `DeployLinuxServer.sh` from Windows Git Bash; the VM only runs the server).
  A failed build never deploys.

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
- Never modify the engine (`X:\UE5.9`, `5.9.0-release`). Every engine or third-party plugin customisation, past
  and present, is recorded in `Docs/UnrealEngine_Customisations.md`; keep it up to date.
  Approved exceptions (patch and restore procedures in that doc, §2a; keep all three applied and review them on every
  engine upgrade): **E59-1** (inline shader map identity fix in `MaterialShader.cpp`, approved 2026-12-17) and
  **E59-2** (mobile lightmap UV primitive-slot fix in `Engine/Shaders/Private/LightmapData.ush`, approved 2026-12-18;
  fixes the Quest lightmap flicker so `r.MeshDrawCommands.UseCachedCommands` stays at its default 1). Any other engine
  modification still needs the user's explicit approval.
  **E59-4** (approved 2026-12-21, retained) makes the mobile custom resolve (tonemap subpass) render pass
  Vulkan-conformant when sample counts are mixed: `VulkanRHI/Private/VulkanRenderpass.h` only, marked `ZeroPay E59-4`.
  It fixes real validation errors but is NOT the Quest GPU hang fix. Keep it applied and review it on every upgrade.
  **E59-3** (temporary GPU diagnostic journal, `zp.DiagJournal`) was REMOVED on 2026-12-21 and **E59-5** was cancelled
  before implementation. Both are archive-only (`I:\GameDev\Backups\UE59_EngineCustomisations\`,
  evidence in `I:\GameDev\E59-3_rev3_runs\`); never re-apply either without approval. The engine must show exactly
  three modified files: `MaterialShader.cpp`, `LightmapData.ush`, `VulkanRenderpass.h`.
- Quest 3 GPU hang (permanent workaround, 2026-12-21): Quest 3 standalone runs at `r.MSAACount=1`, set only in
  `Config/DefaultDeviceProfiles.ini` under `[Meta_Quest_3 DeviceProfile]`. Status: "Quest 3 GPU hang mitigated using a
  device-specific 1x MSAA workaround. Underlying rendering defect unresolved. Re-evaluate on future Unreal Engine or
  Quest driver upgrades." Validated 2026-12-21 for the original TDM level only (DebugMod, Der Riese and GunRange are
  pending regression tests); the investigation is closed, so no further rendering investigation or engine change unless
  the user asks. Never call it fixed. Never move the setting to `DefaultEngine.ini` or a parent profile, never
  change MSAA for Windows/PCVR or other headsets, and never add code, Blueprints, console commands or command-line
  overrides that set `r.MSAACount` on Quest. Never restore MSAA automatically on an upgrade: follow the checklist in
  `Docs/UE5.9_Migration_TechnicalDebt.md` ("Quest 3 GPU hang"). The stencil hazard and VUID 09600 stay separate debt.
- `bShareMaterialShaderCode=False` (`Config/DefaultGame.ini`) is a permanent UGC compatibility requirement: dynamically
  mounted mods depend on inline shader code. Never enable shared material shader code, not even as a workaround.
- Credentials (Docs/Credentials.md): the repository is PUBLIC. Never put a credential in a tracked file, a command
  line, a log or a chat, and never print one (fingerprints only). They live only in the git-ignored
  `Config/GeneratedEngine.ini` (player-client: staged into every package), `Config/DedicatedServerEngine.ini`
  (trusted-server: dedicated server packages only) and `Config/UserEngine.ini` (build machine only: Android signing,
  AFS token; never staged). Release keystores live outside the repository. Never enter credentials through Project
  Settings (it writes tracked `DefaultEngine.ini`). The packaging scripts run
  `Tools/Credentials/Check-ZeroPayCredentials.ps1`; keep it. Rotation and history rewrites need the user's instruction.
- Android signing: the release (upload) keystore is `I:\GameDev\Secrets\ZeroPayVR\android\zeropayvr-upload-v2.jks`, alias
  `zeropayvr-upload`, created by the user with Java 21 keytool (`X:\UnrealToolchains\Java21`); its password is typed
  only into `Config/UserEngine.ini`. The retired `zeropayvr.keystore` exists only in
  `I:\GameDev\Secrets_Offline\ZeroPayVR\2026-12-16_pre-rotation_COMPROMISED\`; never reuse or copy it. Development APKs
  are debug-signed. Android File Server must never ship: keep `bIncludeInShipping=False` and
  `bAllowExternalStartInShipping=False`; development builds are USB-only (`bAllowNetworkConnection=False`,
  `ConnectionType=USBOnly`); its token lives only in `UserEngine.ini` (never `[AUTO]`, never saved from Project
  Settings).
- Voice chat (supported architecture): EOS room tokens are issued only by the dedicated server
  (`Plugins/ZeroPayMod/Source/ZeroPayMod/Voice/`, `Docs/Credentials.md` §2a). Listen-server and standalone games have no
  voice (deferred work in `Docs/UE5.9_Migration_TechnicalDebt.md`). Never put a voice or other privileged EOS client in
  `Config/GeneratedEngine.ini` (only `ClientArtifact`; `VoiceArtifactName=ClientArtifact`), never re-enable EIK's
  client-side `EOSRoomToken`, and never log tokens, ID tokens or HTTP bodies/headers.
  Voice membership is tied to the player's connection and room, not the pawn (no rejoin/new token on respawn).
  Unencrypted dedicated-server transport is accepted for development/trusted-network testing only and is
  release-blocking (`Docs/UE5.9_Migration_TechnicalDebt.md`, "Deferred" item 4).
- The credential pre-commit hook is installed in this clone (`.git/hooks/pre-commit`); never commit with
  `--no-verify`. Credential status and remaining tasks (least-privilege review, first upload key retirement, Meta key hash, mod.io test tokens):
  `Docs/Credentials.md` section 7.
