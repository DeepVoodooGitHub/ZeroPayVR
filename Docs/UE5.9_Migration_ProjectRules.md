# ZeroPayVR – UE 5.9 Migration: Permanent Project Rules

Status: recorded 2026-12-15 on branch `UE5.9-Migration`. These rules apply to this migration and to all later
ZeroPayVR migration, audit and upgrade work.

---

## 1. `/Game/NEW/` is permanently excluded legacy content

All assets under `/Game/NEW/` (on disk: `Content/NEW/`) are legacy source assets. This covers every
subdirectory, whatever the path capitalisation. They are being converted into ZeroPayVR-compatible assets
gradually. They are **not expected to compile, validate or function**.

Many of them depend on Pavlov SDK types and functions that do not exist in this project, for example
`Get Pavlov Player Status`, `Player Proxy` and the Pavlov player status and item structs. That is expected.

### Rules

- Exclude these Blueprints completely from compilation audits.
- Ignore every compilation error and warning that comes from these assets. This includes the roughly 1,900
  `LogBlueprint` errors they write to the editor log at startup.
- Do not repair their graphs.
- Do not investigate their missing Pavlov SDK dependencies.
- Do not install plugins to resolve those dependencies.
- Leave them out of migration success and failure statistics.
- Do not treat their invalidity as a blocker for gameplay testing or packaging.
- Do not delete, move, archive or resave them.
- Keep references from active ZeroPayVR assets to meshes, sounds, textures and other resources in this
  directory. Known examples:
  - `BP_ZP_GunBase_r1` uses `/Game/NEW/mod/snd/Game_SFX/BoardBreak/wall/stone_break_01`.
  - `BP_CODz_DeadPlayerManagement` (UGC6005574) uses two last-stand sound cues and `ProgressBarPivot`.
- Keep the existing `+DirectoriesToNeverCook=(Path="/Game/NEW")` entry in `Config/DefaultGame.ini`.
- If an active asset outside this directory has a genuinely broken dependency on a legacy Blueprint, report the
  problem against the **active** asset, not the legacy one.

---

## 2. ZeroPay-specific modifications to VRExpansionPlugin

ZeroPay ships a project-level copy of VRExpansionPlugin (`Plugins/VRExpansionPlugin`) that carries a local
modification. **Re-apply it after every VRE upgrade.** The UE 5.9 upgrade replaced VRE with clean upstream
source, which dropped the modification and broke `BP_ZP_GunBase_r1` and the UGC6106253 WaW guns. It was restored
on 2026-12-15.

Baseline: the original import (commit `4ff206fc`, 2025-04-17) was upstream VRE commit `12f46005` (2025-03-11),
already carrying the slider change below. The whole plugin was compared against that upstream commit:
Source, `.uplugin`, Config, Resources and Content. OpenXRExpansionPlugin has never been modified.

| File | Change | Status in 5.9 |
|---|---|---|
| `Public/Interactibles/VRSliderComponent.h` | `FVRSliderOnProgressSignature` delegate type; `OnSliderProgress` (BlueprintAssignable); `ReceiveSliderProgressEvent(float CurrentProgress)` (BlueprintImplementableEvent, DisplayName "Slider Progress"); `bDisableSliderAndChildren` and `bExecuteProgressEvent` (EditAnywhere, BlueprintReadWrite) | **Restored** (marked `// ZeroPay`) |
| `Private/Interactibles/VRSliderComponent.cpp` | `bExecuteProgressEvent = false` in the constructor. At the end of `TickGrip_Implementation`, `ReceiveSliderProgressEvent(1 - CurrentSliderProgress)` and `OnSliderProgress.Broadcast(1 - CurrentSliderProgress)` | **Restored** (marked `// ZeroPay`) |
| `Private/GripMotionControllerComponent.cpp` | A `#if 0` block (immediate `SetOwner` on grip), disabled by its author | Not restored: no effect when compiled |
| `Private/VRExpansionFunctionLibrary.cpp` | Two commented-out lines | Not restored: no effect when compiled |
| `Private/Interactibles/VRSliderComponent.cpp` (`CheckSliderProgress`), `Public/VRAIController.h` | Whitespace and line-wrapping only | Not applicable |

Notes:

- `bDisableSliderAndChildren` and `bExecuteProgressEvent` are not read by C++. They exist so Blueprints and
  serialised component templates (the guns and the AWP bolt action) can store them. `OnSliderProgress` fires
  every gripped `TickGrip`, whatever the value of `bExecuteProgressEvent`. This matches the original behaviour.
- After restoration, the generated reflection data (property flags, function flags and metadata) is identical
  to the UE 5.5 build.

---

## 3. Deprecated rendering CVars (UE 5.9)

| Old (deprecated) | Replacement | Change |
|---|---|---|
| `r.TranslucencyVolumeBlur` | `r.TranslucencyLightingVolume.Blur` | Renamed in `Config/DefaultScalability.ini` (EffectsQuality@0–3); value unchanged (0) |
| `r.TranslucencyLightingVolumeDim` | `r.TranslucencyLightingVolume.Dim` | Renamed in `Config/DefaultScalability.ini` (EffectsQuality@0–3); value unchanged (4) |
| `r.Mobile.VirtualTextures` | `r.VirtualTextures`, per platform | Commented out in `Config/DefaultEngine.ini`. Virtual texturing is already off globally (`r.VirtualTextures=False`) and no engine platform ini overrides it, so Quest is unaffected |

---

## 4. Base game and server packaging exclusions (permanent, recorded 2026-12-15)

Every base game and dedicated server build must exclude these directories, and all their descendants, from
cooking and from the packaged pak/container files. This applies to Windows, Linux and Android.

| Directory | On disk | Why |
|---|---|---|
| `/Game/NEW` | `Content/NEW/` | Legacy conversion source material (see section 1). |
| `/Game/ZeroPayMods` | `Content/ZeroPayMods/` | UGC mods (for example `UGC5199871` TDM, `UGC6005574` CODz), cooked and distributed separately through the ZeroPay mod packaging pipeline. |

* **Configuration:** `Config/DefaultGame.ini`, `[/Script/UnrealEd.ProjectPackagingSettings]`:
  `+DirectoriesToNeverCook=(Path="/Game/NEW")` and `+DirectoriesToNeverCook=(Path="/Game/ZeroPayMods")`.
  `/Game/CodZombies` is also never-cooked. Do not remove or weaken these entries, and do not add them to
  `DirectoriesToAlwaysCook`, `MapsToCook` or command-line map lists.
* **Do not confuse** `/Game/ZeroPayMods` with the `/ZeroPayMod/` plugin mount point
  (`Plugins/ZeroPayMod/Content`). That plugin holds core gameplay assets and must be cooked normally (it is in
  `DirectoriesToAlwaysCook`).
* **Verification:** After every base game or server package, list the actual pak/container contents and confirm
  that no `/Game/NEW/` or `/Game/ZeroPayMods/` package (`ZeroPayVR/Content/NEW/...`,
  `ZeroPayVR/Content/ZeroPayMods/...`) is present. Checking the configuration alone is not enough.
* **Dependencies:** If an active base-game asset references excluded content, the reference is left uncooked.
  Report it against the active asset with its packaging impact (a missing asset at runtime). Never resolve it by
  cooking excluded content. For example, `BP_ZP_GunBase_r1` references the legacy sound
  `/Game/NEW/mod/snd/Game_SFX/BoardBreak/wall/stone_break_01`, which is therefore not present in packaged builds.
* **Scope:** These exclusions apply to base game and server packaging. They do not apply to standalone UGC cook
  operations that the user explicitly requests.
* **UGC mod cooks (2026-12-17):** UE 5.9's cooker drops never-cook packages even when they are requested with `-map=`.
  The ZeroPay mod pipeline (`ZeroPayEditorButtonsPlugin_CookPak.cpp`, `ExecuteCookShellCmd`) therefore removes only
  the `/Game/ZeroPayMods` entry **for the mod cook process** with
  `-ini:Game:[/Script/UnrealEd.ProjectPackagingSettings]:-DirectoriesToNeverCook=(Path=\"/Game/ZeroPayMods\")`.
  `DefaultGame.ini` keeps the entry. Never "fix" a mod cook by editing `DefaultGame.ini`. The pack functions refuse to
  build a mod pak that contains no `ZeroPayMods/UGC<ID>/` files.

* **Android/Quest cook root (recorded 2026-12-16):** every Android cook must pass
  `-AdditionalCookerOptions=-PACKAGE=/ZeroPayMod/Oculus/GameInstanceSupport/BP_ZP_GameInstance_OVR_r1`
  (`Quest3CookInConsole.bat` does). The asset is soft-loaded, so without it the Quest build silently lacks Meta → EOS
  login. It must not be cooked for Windows or the Linux server. Details: `UE5.9_Migration_Packaging.md` §3.1.

### 4.1 Editor-only AI tooling data excluded from paks

`Config/DefaultPakFileRules.ini` (section `ExcludeToolsetRegistryManifestSeed`, `bExcludeFromPaks=true`, no
platform filter) removes the following from every base game and server pak:

* `Engine/Plugins/Experimental/ToolsetRegistry/Content/ToolsetManifestSeed.*`
* `Engine/Plugins/Experimental/ToolsetRegistry/Content/ToolsetManifestSeed/...`

UE 5.9's `ToolsetRegistryEditor` module adds these to every cook through `UE::Cook::FDelegates::ModifyCook`.
The plugin is disabled in the Game and Server targets, so the data is unusable at runtime. Keep this rule while
the editor has the Unreal MCP / AI toolset plugins enabled.

### 4.2 Licensing of legacy `/Game/NEW` audio

`/Game/NEW/mod/snd/Game_SFX/BoardBreak/wall/stone_break_01` (and its siblings `stone_break_00/02/04`) was
imported from `.../WraithXCOD/.../exported_files/world_at_war_sp/sounds/...`, which is audio extracted from
*Call of Duty: World at War*. No redistribution rights are established. **Never copy legacy `/Game/NEW` assets
into cooked production directories without confirmed redistribution rights.** On 2026-12-15 the user decided to
clear the `BP_ZP_GunBase_r1` reference to this sound (set it to None) instead of distributing it.
