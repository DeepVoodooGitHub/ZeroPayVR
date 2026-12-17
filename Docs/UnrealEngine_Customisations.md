# ZeroPayVR – Unreal Engine and third-party plugin customisations

This file is the permanent record of every local change ZeroPay has made to Unreal Engine itself and to third-party plugins,
what it was for, and what its status is on the current engine. Keep it up to date whenever an engine or plugin is changed
or upgraded. Personal change markers used in the past: `KILLERJIM`, and `KJ -` in log text.

Current engine: **UE 5.9.0**, source build at `X:\UE5.9` (git, tag `5.9.0-release`, commit `3eff67728`). Audited
2026-12-16: **no local modifications** (no uncommitted, staged or local-only commits).

## 1. Old engine installations (UE 5.5) – audit of 2026-12-16

| Install | What it is | Used for | Result |
|---|---|---|---|
| `X:\UE5-Rel` | UE **5.5.4** source build, git clone of `EpicGames/UnrealEngine`, branch `release`, HEAD `2d53fcab0066` = tag `5.5.4-release`. Matches the GUID `EngineAssociation` of the last UE 5.5 project commit `15a7629`, and the old `LinuxServerCookInConsole.bat`. | ZeroPayVR editor, Win64/Android/Linux server builds (UE 5.5) | **5 modified engine files**, 1 untracked engine config, engine-installed marketplace plugins (with changes, §3). 0 local commits, 0 staged, 0 stashes. Engine binaries were removed (clean-up). |
| `X:\UE5.5\UE_5.5` | Epic Games Launcher UE **5.5.4-40574608** installed build (`InstalledBuild.txt`) | Launcher editor | **Unmodified.** All 276,524 manifest files were compared by SHA-1 against the launcher's own manifest (`.egstore`): 0 non-binary files differ. Missing files are optional platform components that were not installed. Only additions: the engine-installed marketplace plugins and one generated `.csproj.props`. |

Method: `git diff` with CR/whitespace-at-EOL ignored (removes 1,295 line-ending-only files), plus a check that local-only
commits, staged changes and stashes are absent; git-ignored files checked against `Engine/Build/Commit.gitdeps.xml`
(only Setup.bat dependencies and UBT logs found); the launcher install checked against Epic's manifest. Backups and
evidence: `I:\GameDev\Backups\UE55_EngineCustomisations\` (README inside).

## 2. Engine source modifications (UE 5.5.4, `X:\UE5-Rel`)

| # | File / function | UE 5.5 original | ZeroPay change | Likely reason | UE 5.9 | Still needed? | Action |
|---|---|---|---|---|---|---|---|
| E1 | `Engine/Source/Editor/UnrealEd/Private/Commandlets/CookCommandlet.cpp`, `UCookCommandlet::CookByTheBook` (+ helpers `MergePerPlatformDirArray`, `MergePerPlatformStringArray`) | Cook-by-the-book adds only `ProjectPackagingSettings.DirectoriesToAlwaysCook` from the normal config hierarchy. | Also reads `Config/<IniPlatform>/DefaultGame.ini` directly and adds its `+AdditionalAssetDirectoriesToCook=(Path=…)` entries as always-cook directories, with `KJ -` warning logs. (`MergePerPlatformStringArray` is unused.) Used by `Config/Android/DefaultGame.ini` to cook `/ZeroPayMod/Oculus` on Quest only. | Per-platform always-cook: cook the soft-loaded Meta game instance for Quest but not for Windows/Linux. | Not implemented. UE 5.9's cooker reads always-cook directories only from the host packaging settings; platform-layer `DirectoriesToAlwaysCook` is ignored (confirmed in the first Quest package). | Behaviour yes, engine change **no**: replaced by the `-AdditionalCookerOptions=-PACKAGE=/ZeroPayMod/Oculus/GameInstanceSupport/BP_ZP_GameInstance_OVR_r1` argument in `Quest3CookInConsole.bat` (the folder contains only that asset). | **Retire** (replaced). `Config/Android/DefaultGame.ini` and `Config/LinuxServer/DefaultGame.ini` are now dead config. |
| E2 | `Engine/Plugins/Experimental/GPULightmass/.../GPULightmassSettings.cpp`, `UGPULightmassSubsystem::IsRunning` | `Cast<UWorld>(GetOuter())`, return false if null. | Early `return false` if `GetOuter()` is null. | Defensive fix for an editor crash. | Same code as 5.5; `Cast` already returns null for a null outer, so the change has no effect. | No | **Retire** |
| E3 | `.../GPULightmassEditor/Private/GPULightmassEditorModule.cpp`, `FGPULightmassEditorModule::IsRunning` | Dereferences `World->GetSubsystem<UGPULightmassSubsystem>()` without a null check. | Checks the subsystem pointer first. | Editor crash in the GPU Lightmass UI when the editor world has no GPULightmass subsystem (e.g. during map load/teardown). | **Unchanged in 5.9** – still dereferences without a check. | Only if the crash recurs (not seen during the 5.9 migration). Editor-only; the project enables GPULightmass. | **Investigate** (port only if it reproduces) |
| E4 | `Engine/Source/Editor/LandscapeEditor/Private/LandscapeEditorObject.cpp`, `SetGizmoSnapMode`, `UpdateComponentLayerAllowList` | Dereference `ParentMode` without a null check. | Null checks on `ParentMode`. | Landscape editor crash when settings change with no active landscape mode. | Fixed upstream: gizmo actor moved off `ParentMode`, and `UpdateComponentLayerAllowList` checks `ParentMode`. | No | **Retire** |
| E5 | `Engine/Source/Runtime/Slate/Private/Framework/Docking/SDockingTabWell.cpp`, `FDockingConstants::MaxMajorTabSize` | 210 × 50 | 275 × 50 | Wider editor major tabs (cosmetic preference). | 5.9 still 210. | No (cosmetic; not used by the game) | **Retire** (optional personal preference) |
| E6 | `Engine/Config/DefaultEngine.ini` (untracked, new) | Not present | `[/Script/AndroidFileServerEditor.AndroidFileServerRuntimeSettings]` (enabled, USB-only, security token, not in Shipping). | Engine-wide Android File Server defaults for Quest deployment. | The project's `Config/DefaultEngine.ini` already has its own AFS section (project config overrides engine). | No | **Retire** |

## 3. Third-party plugins installed in the old engines (now project-level in UE 5.9)

In UE 5.5 these plugins lived in `Engine/Plugins/MarketPlace/`. For UE 5.9 the used ones were moved into the project
(`Plugins/`, commit `6b06a9d`). Changes to them are **project-level plugin changes**, not engine changes.

| # | Plugin / file / function | Original | ZeroPay change (UE 5.5) | Reason | UE 5.9 project copy | Action |
|---|---|---|---|---|---|---|
| P1 | MetaXRPlatform 1.110.0, `OVRPlatformSubsystem.cpp`, `UOvrPlatformSubsystem::ShouldCreateSubsystem` | Creates the subsystem on every platform except commandlets/build machines. | `#if PLATFORM_WINDOWS return false;` – marked `KILLERJIM - We don't "do" OVR on windows, this subsystem kills PIE start times as it inits and delays for some network stuff`. | Windows/PCVR uses Steam; Meta Platform (entitlement, user ID/nonce → EOS) is only needed on Quest. | **Not present** in MetaXRPlatform 1.210.0. UE 5.9 builds now initialise Meta Platform on Windows (confirmed in the packaged Win64 log: `InitWithWindowsPlatform: ovr_PlatformInitializeWindows successful`). This is why the Meta telemetry crash only appeared after the migration, and is a likely contributor to the deferred 4–5 s PIE start delay. | **Restored 2026-12-16** (§3.1) |
| P2 | EIK 4.8, `EIKVoiceChat/Private/EOSVoiceChatUser.cpp`, channel-exit callback (`OnChannelExited`) | `if (Objects[0])` – indexes an empty array. | `if (Objects.Num() > 0)` | Array-out-of-bounds crash when leaving a voice channel with no bound listener object. | **Not present** (still `if(Objects[0])`). | **Restored 2026-12-16** (§3.1) |
| P3 | EIK 4.8, `OnlineSubsystemEIK/AsyncFunctions/Extra/EIK_BlueprintFunctions.cpp`, `UEIK_BlueprintFunctions::GetUserUniqueID` | Dereferences `PlayerController` without a null check (UE 5 branch). | Returns invalid ID when `PlayerController` is null. | Crash when Blueprints query a player whose controller is gone (e.g. during logout). | **Not present**. | **Restored 2026-12-16** (§3.1) |
| P4 | EIK 4.8, `OnlineSubsystemEIK/AsyncFunctions/Sessions/EIK_FindSessionByID_AsyncFunction.cpp`, `UEIK_FindSessionByID_AsyncFunction::FindSession` | Dereferences `GetUniquePlayerId(0)` without a null check. | Returns early when no user is logged in. | Crash when FindSessionByID runs before EOS login completes. Note: the early return never fires the node's failure delegate, so a Blueprint waiting on it stalls; a port should broadcast failure instead. | **Not present**. | **Restored 2026-12-16** (§3.1) |
| – | EIK 4.8 – 6 other files (`.uplugin`, `EIKSettings.h`, two `Build.cs`, `EIK_SharedFunctionFile.h`, `GoogleOneTap_APL.xml`) | – | Differ from the launcher manifest, but identical in both UE 5.5 installs and in the UE 5.9 project copy's base. | Upstream EIK revision, not ZeroPay edits. | – | None |
| – | PakLoader 1.7, AutoSettings, Tether, MetaXR (OculusXR) 1.106, modio_ue5 / modio_ue5_ui 2.0 | – | No ZeroPay changes found (identical across both UE 5.5 installs apart from stray empty `UnrealEditor.modules` files). No original download is available to diff against, so this is “no evidence of change”, not a proof. | – | PakLoader is project-level (UE 5.9 API port only). OculusXR, modio and ModioComponentUI are disabled in the UE 5.9 project; AutoSettings and Tether are not used. | None |

### 3.1 Restored in UE 5.9 (2026-12-16, project-level only; the engine stays unmodified)

| # | File | UE 5.9 change | Verification before the change |
|---|---|---|---|
| P1 | `Plugins/MetaXRPlatform/Source/OVRPlatform/Private/OVRPlatformSubsystem.cpp`, `ShouldCreateSubsystem` | Returns false when `PLATFORM_WINDOWS && ZEROPAY_DISABLE_OVR_SUBSYSTEM_ON_WINDOWS` (defaults to 1; build with 0 to undo). Android unchanged; `OculusPlatform` stays enabled; the telemetry workaround stays in place as a second line of defence. | No project C++ uses the subsystem (EIK's Oculus auto-login is commented out and compiled out). The only active asset referencing `/Script/OVRPlatform` is `BP_ZP_GameInstance_OVR_r1`, which is cooked for Android only. `BP_ZP_GameInstance_r1` selects by platform: "WINDOWS FLOW" = Steam (`EIK_ECT_STEAM_SESSION_TICKET`), "QUEST 3 / OCULUS FLOW" = soft-loaded OVR helper. The plugin's own request helpers null-check `GetSubsystem<UOvrPlatformSubsystem>()`. |
| P2 | `Plugins/EOSIntegrationKit/Source/EIKVoiceChat/Private/EOSVoiceChatUser.cpp` | `if(Objects[0])` → `if (Objects.Num() > 0 && IsValid(Objects[0]))` at all three sites with the same pattern in UE 5.9: `OnChannelDisconnected` (the UE 5.5 fix), and the participant-joined and participant-left branches of `OnChannelParticipantStatusChanged`. Voice routing, delegate order (`OnVoiceChatChannelExitedDelegate`, `RemoveChannelSession`) unchanged. | UE 5.9 EIK still indexed the possibly-empty array at all three sites. |
| P3 | `Plugins/EOSIntegrationKit/Source/OnlineSubsystemEIK/AsyncFunctions/Extra/EIK_BlueprintFunctions.cpp`, `GetUserUniqueID` | `!IsValid(PlayerController)` → `bIsValid = false`, empty `FEIKUniqueNetId` (the same result the function already returns for a missing player state). Build fix in the same file: three unreachable `break;` after `return` in `GetLoginStatus` removed (clang `-Wunreachable-code-break` once the file compiles outside the unity build). | – |
| P4 | `Plugins/EOSIntegrationKit/Source/OnlineSubsystemEIK/AsyncFunctions/Sessions/EIK_FindSessionByID_AsyncFunction.cpp`, `FindSession` | Null-checks the identity interface and the local user ID. On failure: `OnFail` broadcast once (guarded by `bDelegateCalled`), then `SetReadyToDestroy` + `MarkAsGarbage`, exactly like the node's existing failure paths, so the Blueprint node completes instead of waiting or crashing. | Improves on the UE 5.5 fix, which returned silently. |
| P5 | `Plugins/EOSIntegrationKit/Source/EIKVoiceChat/Functions/EVIK_Functions.cpp`, `UEVIK_Functions::EOSRoomToken` (2026-12-17) | Client-side room-token minting disabled: unless `ZEROPAY_ALLOW_CLIENT_VOICE_ROOM_TOKEN` is defined to 1 (default 0) the function logs one error and fires its delegate with failure; the original body is compiled out. The four `UE_LOG` lines that printed the OAuth response, the room response, the client base URL and the participant token are deleted (also from the compiled-out body). | The path needed a privileged voice client secret in every player build. Tokens are now issued by the dedicated server (`ZeroPayMod/Voice`, `Docs/Credentials.md` §2a). Backup of the original: `I:\GameDev\Backups\VoiceRedesign_2026-12-17\EVIK_Functions.cpp.orig`. |
| P6 | `Plugins/EOSIntegrationKit/Source/EIKShared/Private/EOSSDKManager.cpp`, `LogAuthInfo` / `LogConnectInfo` (the `EOSSDK INFO` console dump) (2026-12-17) | `AccessToken`, `RefreshToken` and both `IdToken` lines print `<redacted>` instead of the value (they were already excluded from Shipping; now also from Development). | Tokens must never reach logs. Backup: `...\VoiceRedesign_2026-12-17\EOSSDKManager.cpp.orig`. |

Backups: `I:\GameDev\Backups\ZeroPayVR_MetaXRPlatform_WindowsSubsystemOff_2026-12-16\` (P1, because MetaXRPlatform is
not in git: original, modified, patch, checksums). P2–P4 are in git with the EIK source. The UE 5.5 originals stay in
`I:\GameDev\Backups\UE55_EngineCustomisations\`.

P5–P6 (2026-12-17) are compiled but not yet packaged or runtime-tested; their regression tests are the voice tests in
`Docs/UE5.9_Migration_TechnicalDebt.md` ("Voice: dedicated-server tokens").

Status: the rebuilt packages passed runtime regression testing on Windows, Quest 3, Linux server connectivity and voice
(reported by the user, 2026-12-16). The edge cases below were not individually confirmed.

Regression tests: Windows desktop/PCVR – Steam login, EOS login, join the Linux server, no `LogOvrPlatform`
initialisation lines in the log, faster PIE start. Quest – Meta entitlement, Meta user ID/nonce → EOS login,
`UOvrPlatformSubsystem::Initialize` still logged. Voice – join/leave voice channels, a player leaving while in voice,
quitting the Quest client mid-session. FindSessionByID before and after EOS login (before login it must fire OnFail).

## 4. Project-level plugin customisations already tracked

* **VRExpansionPlugin** – ZeroPay `VRSliderComponent` progress events (`// ZeroPay`), restored in UE 5.9. Re-apply on
  every VRE upgrade. Details: `UE5.9_Migration_ProjectRules.md` §2.
* **MetaXRPlatform 1.210.0** – P1 above, plus the Windows-only telemetry crash workaround in `OVRPlatformEngineTelemetry.cpp`
  (`ZEROPAY_DISABLE_OVR_UNIFIED_TELEMETRY`). Details and patch: `UE5.9_Migration_ThirdParty.md`.
* **EOSIntegrationKit** – P2–P6 above, plus UE 5.9 API/memory-safety migration changes (e.g. `EIKStringBuffers` in
  `EIK_SharedFunctionFile.h`); known defects in `UE5.9_Migration_TechnicalDebt.md`.
* **PakLoader** – UE 5.9 API port (`FPakFile::FFilenameIterator` no longer copyable).
* ZeroPay's own plugins (`ZeroPayMod`, `ZeroPayModCore`, editor plugins) are project code, not customisations.

## 5. Engine-level rules from now on

* Do not modify `X:\UE5.9`. Prefer project-level solutions (command-line options, project config, project plugins).
* If an engine change becomes unavoidable, commit it in the engine repo on a local branch (for example
  `zeropay/5.9`), export it as a patch to `I:\GameDev\Backups\`, and add a row to this file.
