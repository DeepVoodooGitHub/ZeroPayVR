# ZeroPayVR – UE 5.9 Migration: Known Technical Debt

Status: recorded 2026-12-14, on branch `UE5.9-Migration`, before the first UE 5.9 editor launch.
Scope: issues found during the C++ migration and the EIK memory-safety review that were **deliberately not
fixed** at this stage. Revisit them after runtime validation (Quest + PCVR + Linux dedicated server).

EIK = EOS Integration Kit 4.8 (`Plugins/EOSIntegrationKit`), EOS SDK 1.16.4. All line numbers refer to the
checkpoint commit.

Priority is ordered by relevance to what ZeroPayVR actually uses today:

* EOS **DeviceID login** through `EIK_Login_AsyncFunction` / `UserManagerEOS`.
* Sessions, P2P and dedicated servers through `EIK_FindSessions_AsyncFunction`, `EIK_JoinSession_AsyncFunction`,
  `EIK_CreateLobby_AsyncFunction` and the EIK online subsystem (`OnlineSessionEOS`, `NetDriverEIK`).
* EIK voice (`EIKVoiceChat`) with positional playback through `UEIKVoiceChatSynthComponent`.
* Meta Quest entitlement through MetaXRPlatform, which does not involve EIK.

---

## P1 – affects functionality ZeroPayVR uses

### 1. VoiceChatSynth routing touches UObjects on the EOS RTC audio thread

* **Where:** `Source/EIKVoiceChat/Private/EOSVoiceChatUser.cpp`, `FEOSVoiceChatUser::OnChannelAudioBeforeRender` (~line 2460).
* **What:** The function is the EOS `AddNotifyAudioBeforeRender` (unmixed) callback, and it runs on the RTC audio
  thread. It reads `GEngine->GetWorldContexts().Last()`, the GameState `PlayerArray`, `APlayerState::GetPawn()`
  and `AActor::GetComponents<UEIKVoiceChatSynthComponent>()`, then pushes samples into the components. None of
  this is thread-safe against the game thread. Under load, or when a player or pawn is destroyed or a map
  travels, this can read freed or partially-destroyed objects.
* **Origin:** Upstream EIK design. It predates the UE 5.9 migration and was preserved as-is.
* **Used by:** Mod character Blueprints `UGC5199871` (TDM desktop + VR) and `UGC6005574` (CODz VR) via
  `EIKVoiceChatSynthComponent`.
* **Proposed fix (not applied):**
  1. Keep a game-thread-maintained map `ParticipantId -> TWeakObjectPtr<UEIKVoiceChatSynthComponent>`, updated
     on pawn possession and voice-component registration.
  2. Make the audio callback do only a lock-protected lookup plus a lock-free sample push.
  3. Test with 2+ clients, then add joins/leaves, map travel and pawn respawn while speaking.
* **Also check:** `UWorld` selection uses `GetWorldContexts().Last()`, which is wrong in PIE with multiple clients.

### 2. Async Blueprint node lifetime and delegate bindings

* **Where:** `Source/OnlineSubsystemEIK/AsyncFunctions/**`.
* **Nodes ZeroPayVR uses:**
  * `EIK_Login_AsyncFunction` (DeviceID): 7 references in Content.
  * `EIK_FindSessions_AsyncFunction`: 5.
  * `EIK_JoinSession_AsyncFunction`: 3.
  * `EIK_CreateLobby_AsyncFunction`: 3.
* **What:**
  * None of the async nodes call `RegisterWithGameInstance` or otherwise root themselves. They stay alive only
    while the Blueprint graph references them, so a GC during a long request (e.g. a slow FindSessions) can
    collect the node and the result is silently dropped.
  * The four nodes above bind with `AddUObject(this, …)` to **shared** OSS multicast delegates
    (`OnLoginCompleteDelegates`, `OnFindSessionsCompleteDelegates`, `OnJoinSessionCompleteDelegates`,
    `OnCreateSessionCompleteDelegates`) and **never remove the binding**. The bindings are weak, so there is no
    use-after-free, but stale bindings accumulate. Two concurrent nodes of the same kind both receive each
    other's completion. The node calls `MarkAsGarbage()` on itself right after broadcasting.
  * About 91 other async/SDK wrappers pass `this` as EOS `ClientData` (raw pointer). If such a node is collected
    before the SDK callback fires, the callback dereferences a freed UObject. ZeroPayVR content does not use
    these SDK-level nodes today.
* **Proposed fix (not applied):** Call `RegisterWithGameInstance` in `Activate`, store the `FDelegateHandle` and
  remove it on completion, and for raw-`ClientData` nodes route through a `TWeakObjectPtr` holder.

---

## P2 – latent, not on ZeroPayVR's current code paths

### 3. SDK-level `*_Release` Blueprint functions free Unreal-owned memory — DO NOT CALL

These Blueprint-callable functions pass a pointer to an **Unreal-side copy** (a struct member or a local copy of
a `USTRUCT`'s `Ref`) to the EOS SDK's `*_Release`. EOS `*_Release` functions may only be given structures that
the SDK itself allocated through the matching `Copy*` call. Calling any of them corrupts the heap (it frees
memory the SDK never allocated) or double-frees SDK strings.

> **Rule: none of the functions below may be called from Blueprint or C++ until their ownership semantics are
> corrected.** No ZeroPayVR content references them as of this checkpoint (binary search of `Content/` and mod
> content). Re-check after adding any EIK SDK-level node. They were intentionally **not** turned into no-ops.

| # | Blueprint display name | C++ function | File |
|---|---|---|---|
| 1 | EOS_Auth_IdToken_Release | `UEIK_AuthSubsystem::EIK_Auth_IdToken_Release` | `SdkFunctions/AuthInterface/EIK_AuthSubsystem.cpp` |
| 2 | EOS_Auth_Token_Release | `UEIK_AuthSubsystem::EIK_Auth_Token_Release` | same |
| 3 | EOS_Connect_ExternalAccountInfo_Release | `UEIK_ConnectSubsystem::EIK_Connect_ExternalAccountInfo_Release` | `SdkFunctions/ConnectInterface/EIK_ConnectSubsystem.cpp` |
| 4 | EOS_Connect_IdToken_Release | `UEIK_ConnectSubsystem::EIK_Connect_IdToken_Release` | same |
| 5 | EOS_Ecom_CatalogItem_Release | `UEIK_EcomSubsystem::EIK_Ecom_CatalogItem_Release` | `SdkFunctions/EcomInterface/EIK_EcomSubsystem.cpp` |
| 6 | EOS_Ecom_CatalogOffer_Release | `UEIK_EcomSubsystem::EIK_Ecom_CatalogOffer_Release` | same |
| 7 | EOS_Ecom_CatalogRelease_Release | `UEIK_EcomSubsystem::EIK_Ecom_CatalogRelease_Release` | same |
| 8 | EOS_Ecom_Entitlement_Release | `UEIK_EcomSubsystem::EIK_Ecom_Entitlement_Release` | same |
| 9 | EOS_Ecom_KeyImageInfo_Release | `UEIK_EcomSubsystem::EIK_Ecom_KeyImageInfo_Release` | same |
| 10 | EOS_Leaderboards_LeaderboardDefinition_Release | `UEIK_LeaderboardsSubsystem::EIK_Leaderboards_LeaderboardDefinition_Release` | `SdkFunctions/LeaderboardsInterface/EIK_LeaderboardsSubsystem.cpp` |
| 11 | EOS_Leaderboards_LeaderboardRecord_Release | `UEIK_LeaderboardsSubsystem::EIK_Leaderboards_LeaderboardRecord_Release` | same |
| 12 | EOS_Leaderboards_LeaderboardUserScore_Release | `UEIK_LeaderboardsSubsystem::EIK_Leaderboards_LeaderboardUserScore_Release` | same |
| 13 | EOS_Lobby_Attribute_Release | `UEIK_LobbySubsystem::EIK_Lobby_Attribute_Release` | `SdkFunctions/LobbyInterface/EIK_LobbySubsystem.cpp` |
| 14 | EOS_LobbyDetails_Info_Release | `UEIK_LobbySubsystem::EIK_LobbyDetails_Info_Release` | same |
| 15 | EOS_LobbyDetails_MemberInfo_Release | `UEIK_LobbySubsystem::EIK_LobbyDetails_MemberInfo_Release` | same |
| 16 | EOS_PlayerDataStorage_FileMetadata_Release | `UEIK_PlayerDataStorageSubsystem::EIK_PlayerDataStorage_FileMetadata_Release` | `SdkFunctions/PlayerDataStorageInterface/EIK_PlayerDataStorageSubsystem.cpp` |
| 17 | EOS_Presence_Info_Release | `UEIK_PresenceSubsystem::EIK_Presence_Info_Release` | `SdkFunctions/PresenceInterface/EIK_PresenceSubsystem.cpp` |
| 18 | EOS_RTCAudio_InputDeviceInformation_Release | `UEIK_RTCSubsystem::EIK_RTCAudio_InputDeviceInformation_Release` | `SdkFunctions/RTCInterface/EIK_RTCSubsystem.cpp` |
| 19 | EOS_RTCAudio_OutputDeviceInformation_Release | `UEIK_RTCSubsystem::EIK_RTCAudio_OutputDeviceInformation_Release` | same |

The earlier validation report estimated "about 18". A full re-scan for this document found 19, which is the
verified list above.

**Related, lower risk:**

* `EIK_Achievements_DefinitionV2_Release` and `EIK_Achievements_PlayerAchievement_Release` release a raw pointer
  to SDK memory held in the USTRUCT (`DefinitionRef` / `PlayerAchievementRef`). This is legitimate exactly once.
  Blueprint struct copies make double-release easy, and the pointer dangles afterwards.
* `EIK_Ecom_Transaction_GetTransactionId` calls `EOS_Ecom_Transaction_GetTransactionId` with null output buffers
  (so it can never succeed) and releases the caller's transaction handle internally.
* The handle-type releases (`EIK_ActiveSession_Release`, `EIK_SessionModification_Release`,
  `EIK_SessionSearch_Release`, `EIK_LobbyDetails_Release`, `EIK_LobbyModification_Release`,
  `EIK_LobbySearch_Release`, `EIK_PresenceModification_Release`,
  `EIK_PlayerDataStorageFileTransferRequest_Release`) are correct in principle. Calling them twice on copies of
  the same handle struct double-frees.

**Proposed fix (needs approval, changes behaviour):** Store the SDK-allocated pointer returned by the matching
`Copy*` call inside the USTRUCT (or a ref-counted holder), release only that pointer, and null it afterwards.
Until then the functions remain as shipped by EIK.

### 4. Remaining per-call memory leaks (raw `new[]` never freed)

Each leak is small (bytes to a few KB per call). None is on ZeroPayVR's login, session or voice path today.

| File | Allocation |
|---|---|
| `SdkFunctions/LobbyInterface/EIK_Lobby_CreateLobby.h` (~l.109) | `AllowedPlatformIds` array (`uint32_t[]`) |
| `SdkFunctions/SessionsInterface/EIK_SessionsSubsystem.h` (~l.90) | `AllowedPlatformIdsArray` (`uint32_t[]`) |
| `SdkFunctions/SessionsInterface/EIK_SessionsSubsystem.cpp` (~l.247) | `PlatformIdsData` (`uint32_t[]`) |
| `SdkFunctions/SessionsInterface/EIK_SessionsSubsystem.cpp` (~l.782) | `InOutBufferLength` (`new int32_t`) |
| `SdkFunctions/SessionsInterface/EIK_Sessions_UnregisterPlayers.cpp` (~l.29) | `PlayersToUnregister` (RegisterPlayers frees its equivalent) |
| `SdkFunctions/LeaderboardsInterface/EIK_Leaderboards_QueryLeaderboardUserScores.h` (~l.54/60) | `TempUserIds`, `TempStatInfo` |
| `SdkFunctions/ConnectInterface/EIK_Connect_QueryProductUserIdMappings.cpp` (~l.49) | `TargetProductUserIds` |
| `SdkFunctions/EcomInterface/EIK_Ecom_Checkout.h` (~l.53) | `EntriesArray` |
| `SdkFunctions/EcomInterface/EIK_Ecom_QueryOwnershipBySandboxIds.h` (~l.34) | `SandboxIds` pointer array |
| `SdkFunctions/EcomInterface/EIK_Ecom_RedeemEntitlements.cpp` (~l.47) | `EntitlementIds` |
| `SdkFunctions/StatsInterface/EIK_Stats_IngestStat.cpp` (~l.31) | `TempStats` |
| `SdkFunctions/EIK_SharedFunctionFile.h` (~l.171) | `OutBuffer` in the ProductUserId → string helper |
| `AsyncFunctions/Extra/EIK_SanctionsAsyncFunction.cpp` (~l.83) | `OutSanction` pointer array |

**Proposed fix:** Replace with `TArray` storage owned by the builder object or by the stack frame of the SDK call,
using the same pattern as the 4.8.5 dangling-pointer fixes.

---

## P3 – functional gaps or cosmetic

### 5. `GetChannelCallStats` returns empty

* **Where:** `EIKVoiceChat/Private/EOSVoiceChat.cpp:652` → `FEOSVoiceChatUser::GetChannelCallStats`.
* **What:** It returns an empty `TOptional` and never broadcasts call stats. This **matches the engine's own UE 5.9
  `EOSVoiceChat`**. EOS SDK 1.16.4 only offers `EOS_RTC_AddNotifyRoomStatisticsUpdated`, which delivers an
  undocumented opaque JSON string. EIK already exposes that to Blueprint (`EIK_RTC_AddNotifyRoomStatisticsUpdated`).
* **Impact:** None today. No ZeroPayVR code or content consumes `IVoiceChat` call stats.
* **Recommendation:** Leave as is unless a voice-quality HUD is needed. If so, parse the RTC statistics JSON once
  its format has been confirmed against a live session.

### 6. Remaining deprecated APIs (UE 5.9 C4996 warnings – will break in a future engine release)

| Module / file | Deprecated API | Replacement |
|---|---|---|
| EIKEditor `Private/EIKEditor.cpp` | `ILauncherProfile::SetBuildConfiguration/SetCookMode/AddCookedPlatform/SetDeploymentMode/SetLaunchMode/SetPackagingMode/SetArchive/SetArchiveDirectory`, `ILauncherProfileManager::SaveProfile` | `GetFirstBuildCookRun()` API, `SaveJSONProfile` |
| EIKShared `Private/Windows/WindowsEOSSDKManager.cpp`, EIKVoiceChat `Private/Windows/WindowsEOSVoiceChat.cpp`, OnlineSubsystemEIK `Private/Windows/WindowsEOSHelpers.cpp` | `PLATFORM_64BITS` | Remove the check (UE is 64-bit only) |
| OnlineSubsystemEIK `AsyncFunctions/Beacons/PingClient.cpp` | `AOnlineBeaconClient::OnFailure()` | `OnFailure(FBeaconFailureContext)` |
| OnlineSubsystemEIK `AsyncFunctions/Extra/EIK_BlueprintFunctions.cpp`, `AsyncFunctions/SupportTickets/EIK_SendSupportTicket_Async.cpp` | `FJsonObject::SetNumberField/SetStringField(const FString&…)` | `FStringView` overloads |
| OnlineSubsystemEIK `Private/OnlineSubsystemModuleEIK.cpp` | `FCoreDelegates::OnPostEngineInit` | `FCoreDelegates::GetOnPostEngineInit()` |
| ZeroPayEditorButtonsPlugin `Private/ZeroPayEditor_AtlasReducer.cpp` | `UMaterial::bUsedWithStaticLighting` | `GetUsageByFlag()` |
| ZeroPayEditorPlugin `Private/ZeroPayEditorCommands.cpp` | `FInputGesture` | `FInputChord` |

Warnings are reported, not suppressed. None of them affects runtime behaviour in UE 5.9.

---

## Related non-EIK notes recorded during the migration

* **Dependencies pulled in by All Toolsets:** In the **Editor**, UE 5.9's `AllToolsets` (enabled by default) pulls
  in gameplay plugins that ZeroPayVR did not use under 5.5: GameplayAbilities, GameFeatures, ModularGameplay,
  CommonUI, DataRegistry, Mutable, ChaosClothAsset, WorldConditions, CommonConversation and others. Packaged
  targets exclude the AI tooling (see `Source/ZeroPayVR.Target.cs`, `ZeroPayVREditorOnlyTooling`), so these
  plugins are **not** in packaged builds. **Do not author content that references them** (for example a CommonUI
  widget or a GAS ability). It would load in the editor but fail in packaged game and server builds.
* **Mover:** The Mover and NetworkPrediction plugins are compiled into all targets because VRExpansionPlugin
  depends on them (as in 5.5). Character movement remains VRE's CharacterMovementComponent-based implementation.
  No migration to Mover was made.
* **Iris:** It is compiled in (VRE `SetupIrisSupport`) but not enabled. `net.Iris.UseIrisReplication` is not set
  anywhere.

---

## Runtime validation checkpoint (2026-12-15)

Desktop, PCVR, TDM listen-server and dedicated-server PIE testing passed. The two crashes found during runtime
validation have not recurred since their repairs.

### Fixes applied during runtime validation

| Fix | Where | Notes |
|---|---|---|
| Meta Windows telemetry crash | `Plugins/MetaXRPlatform` (outside Git) | Windows-only early-out in `OVRPlatformEngineTelemetry.cpp`. Restore and re-apply steps are in `UE5.9_Migration_ThirdParty.md`. |
| Bullets colliding with each other | `BP_ZP_Bullet_Base_r1` | `CollisionSphere` and `BuzzingSphere` now **ignore** the `Bullet` (GameTraceChannel6) and `BulletTrace` channels. The graph's function calls are unchanged. |
| Bot re-entrant unpossess crash (`AAIController::OnUnPossess`, AIController.cpp:570) | `BP_ZP_PlayerBot_AIController.OnPlayerBotDeathEvent` | `OnBotDeath` is broadcast only if `GetControlledPawn() == None` **and** `NOT IsActorBeingDestroyed()`. PIE teardown, `RemoveBot` and controller destruction no longer trigger `SpawnBot`/`Possess` while `UnPossess` is still running. Backup: `I:\GameDev\Backups\ZeroPayVR_BotDeathGuard_2026-12-15\`. |
| Quest supported devices | `Config/DefaultEngine.ini`, `com.oculus.supportedDevices` | `quest|quest2|questpro|quest3` → `quest2|questpro|quest3|quest3s`. This drops Quest 1, which current Meta OS/SDK no longer support, and adds Quest 3S. |

### OpenXR `SupportedTargetPlatforms` in `ZeroPayVR.uproject`

* **What changed:** When the UE 5.9 editor opened the project (2026-12-15 10:26), it removed
  `"SupportedTargetPlatforms": ["Win64","Linux","Android"]` from the `OpenXR` and `OpenXRHandTracking` plugin
  references.
* **Why:** In UE 5.5, `OpenXR.uplugin` and `OpenXRHandTracking.uplugin` declared exactly those three platforms.
  The UE 5.9 descriptors declare no platform list at plugin or module level, so they are supported everywhere,
  and the editor rewrites project references to match.
* **Effect:** `FPluginReferenceDescriptor::IsSupportedTargetPlatform` and UBT's `IsSupportedTargetPlatform`
  treat an empty list as "all platforms".
  * Win64, Linux (including the dedicated server) and Android are enabled before and after, so their packaged
    output does not change.
  * The only difference is that OpenXR is also enabled for platforms ZeroPayVR does not ship (Mac, iOS and others).
  * Keeping the old list would not break anything either. UBT only errors when the *plugin* descriptor excludes
    the target platform (`UEBuildTarget.cs`, "mismatched 'SupportedTargetPlatforms'"), and it does not.
* **Recommendation:** Accept the editor's version. If it is reverted, the editor will remove the lists again on
  the next project load.
* `OculusPlatform` stays `Win64` + `Android` only. Its modules carry `PlatformAllowList` `Win64`/`Android`, so the
  Linux server excludes it.

### Deferred issues (recorded, deliberately NOT repaired)

1. **Dead TDM players occasionally do not respawn.**
   * Reported intermittently during TDM PIE testing; no reliable reproduction yet.
   * Suspects:
     * the human player's death → respawn chain in `BP_TDM_GameMode` and `BP_ZP_VRCharacter_r1`;
     * timer or `DoOnce` state surviving a death;
     * a respawn request issued before the old pawn is fully unpossessed.
   * The bot guard does **not** touch player respawning.
   * Next step: capture server and client logs around a failed respawn (controller, pawn, possession state,
     game-mode respawn calls) before changing anything.
2. **Bullet spawn collision warnings.**
   * Both spawn sites in `BP_ZP_GunBase_r1` (`PerformHitLogic_SERVER`, `VisualiseFiredBullet`) use
     `AdjustIfPossibleButDontSpawnIfColliding`. Bullets spawned inside or against the muzzle, hand or pawn
     geometry are rejected, with a "SpawnActor failed because of collision at the spawn location" warning.
   * First seen after the bullet asset was resaved in UE 5.9; not proven to be caused by the migration.
   * Options:
     * spawn with `AlwaysSpawn`, which the bullet CDO already defaults to, and rely on the bullet's own
       ignore rules;
     * move the spawn point;
     * ignore the owner pawn in the bullet's collision.
3. **Quest 3 wired USB Link performance.**
   * Reported as poor performance over a wired Link cable during PCVR testing. Not yet measured or compared with Air Link.
   * Investigate with `stat unit`/`stat gpu` and Meta Link encode settings (resolution, bitrate, ASW) before
     changing any project rendering settings. Rendering settings must not be changed without approval.
4. **PIE startup delay of about 4–5 s.**
   * PIE takes about 4–5 seconds to start (reported during runtime validation; not measured against UE 5.5).
   * Probable contributors:
     * the `AllToolsets` editor plugins;
     * EOS platform initialisation per PIE instance;
     * Blueprint and Niagara first-use compilation.
   * Profile with `-trace=cpu` / Unreal Insights on a PIE start before acting.
   * 2026-12-16: the UE 5.5 Meta Platform-off-on-Windows customisation was restored (see
     `UnrealEngine_Customisations.md` P1); its original purpose was this PIE delay. Re-measure before profiling.
5. **Outstanding EIK technical debt.** Items 1–6 above are all still open, notably:
   * P1 #1 — voice-chat routing on the RTC audio thread;
   * P1 #2 — async node lifetime and delegate bindings;
   * P2 #3 — unsafe `*_Release` functions;
   * P2 #4 — small leaks.

   Packaged multiplayer and voice tests on Quest and the Linux server are the first real exposure of P1 #1.
6. **A departed player's pawn stays in the world (recorded 2026-12-16; not a migration blocker).**
   * When a Quest 3 player quits, their pawn remains visible to the other players, possibly until the network
     connection times out.
   * Unknown whether Windows desktop and PCVR clients show the same behaviour.
   * Not investigated or changed yet. Future investigation should cover:
     * graceful quit (menu quit, closing the app) versus abrupt disconnection (headset sleep, app kill, network
       loss), and the time until the pawn disappears in each case;
     * whether the server's `GameMode` `Logout` / `OnLogout` runs, and when;
     * controller and pawn cleanup: unpossess or destroy on logout, and the VR character's own cleanup;
     * EOS/EIK session departure (unregister player, leave session) on the client and the server;
     * network timeout handling: the `ConnectionTimeout` / `InitialConnectTimeout` net driver settings, and whether the
       Quest client closes its connection cleanly when the app is suspended or quit.

---

## First UE 5.9 Windows Development package (2026-12-15)

* **Output:** `I:\GameDev\Builds\Win64_Dev_UE59` (pak only, as configured: `UsePakFile=True`,
  `bUseIoStore=False`).
* **Diagnostics:** `Saved/PackagingDiagnostics_Win64_2026-12-15/`, which holds the logs, the pak listing and
  the cook metadata, including `DevelopmentAssetRegistry.bin` for the mod pipeline.
* **Build:** `X:\UE5.9` is a source engine, so the monolithic game target uses a unique build environment
  (intermediates go under the project's `Intermediate/`). The first build compiles all engine game modules
  (about 35 min).
* **Cook result: failed** with 2 identical `Content is missing from cook` errors (`CookContentMissingSeverity=Error`,
  the engine default in 5.5 and 5.9):
  * `BP_ZP_GunBase_r1` holds a soft (`StartupSoftObjectPath`) reference to the legacy sound
    `/Game/NEW/mod/snd/Game_SFX/BoardBreak/wall/stone_break_01`, which is never cooked.
  * The cook itself completed. The package was produced by re-running UAT with `-skipcook` on that complete
    cook output.
  * **Permanent fix (needs approval, Blueprint change):** point `BP_ZP_GunBase_r1` at a non-legacy copy of
    the sound, for example under `/ZeroPayMod/Audio`. Until then, the sound is absent in packaged builds,
    exactly as in the UE 5.5 package, and every full cook will exit with code 25.
* **ToolsetRegistry manifest data in the pak:**
  * UE 5.9's `ToolsetRegistryEditor` module (loaded by the cook commandlet) adds
    `/ToolsetRegistry/ToolsetManifestSeed` and 8 generated manifest assets to every cook through
    `UE::Cook::FDelegates::ModifyCook`.
  * They are data only. No ToolsetRegistry, MCP or AI toolset module is compiled into the game, and the
    plugin is in `UBT_TARGET_DISABLED_PLUGINS`, so it is not mounted at runtime.
  * **Optional cleanup (needs approval):** a `Config/DefaultPakFileRules.ini` rule excluding
    `.../Engine/Plugins/Experimental/ToolsetRegistry/...`, which needs a re-stage only, or
    `DirectoriesToNeverCook=/ToolsetRegistry`, which needs a re-cook.
* **UGC compatibility:** UGC paks cooked with UE 5.5 are not expected to load in a UE 5.9 game (package and
  engine version change). Recook the mods in `/Game/ZeroPayMods` with UE 5.9 through the mod pipeline before
  testing mod content such as TDM in the packaged game.
* **Resolved 2026-12-15 (user decision):** `BP_ZP_GunBase_r1` → function `SetBodySocketMaterial` →
  `PlaySound2D` (`K2Node_CallFunction_1`, the second Sequence output after the body-socket highlight overlay,
  `bIsUISound=true`). Its `Sound` pin default was cleared from
  `/Game/NEW/mod/snd/Game_SFX/BoardBreak/wall/stone_break_01` (CoD: World at War extraction, no redistribution
  rights) to None. Nothing else in the Blueprint changed. The Blueprint and all 34 derived weapon Blueprints
  compile cleanly, and only `BP_ZP_GunBase_r1` was saved.
  Backup: `I:\GameDev\Backups\ZeroPayVR_GunBaseSoundFix_2026-12-15\`.
* **ToolsetRegistry manifest data:** excluded from paks by `Config/DefaultPakFileRules.ini` (see section 4.1 of
  the project rules).
* **Second package (2026-12-15 15:56):**
  * The full fresh cook succeeded: 6,701 packages, **0 errors**, 70 known warnings. UAT exit code was 0.
  * The game target was up to date, so nothing was recompiled.
  * The pak is identical to the first package except that the 18 ToolsetRegistry manifest files are excluded.
  * Diagnostics: `Saved/PackagingDiagnostics_Win64_2026-12-15_run2/`.
  * The first package was preserved in `I:\GameDev\Backups\ZeroPayVR_Win64Package_Run1_2026-12-15\`.
* **Linux dedicated server deployment directory (when authorised):** `I:\GameDev\ZP_Bin_LinuxServer`, which is
  shared with the Ubuntu VM.
* **Permanent Linux dedicated server deployment directory:** `I:\GameDev\ZP_Bin_LinuxServer`.

## Packaged-game mod download investigation (2026-12-15)

Evidence (packaged runtime `Saved`, logs, `state.json`, crash reports):
`I:\GameDev\Backups\ZeroPayVR_ModDownloadEvidence_2026-12-15\`. The packaged game writes to
`<build>\ZeroPayVR\Saved` (not `%LOCALAPPDATA%`).

### Confirmed root cause: mod.io returns 404 for downloads because the game is not accepted
* Game 10012 is **`status = 0` (NOT_ACCEPTED)** with `date_live = 0`, and it is absent from public listings.
* `api_access_options = 3` means OPEN plus DOWNLOADS (direct downloads, no verification hash). AUTHORISED_DOWNLOADS
  (4) and PAID_DOWNLOADS (8) are off.
* Platform filtering is enabled (windows, linux, android, oculus), and every mod has one modfile per platform.
* Mod.io documentation for `GET /games/{game}/mods/{mod}/files/{file}/download`: *"For an unaccepted game, the caller
  must be a game team member, hold a token issued via the game API key, or subscribe to or own the requested mod;
  otherwise the response is 404."* Direct-download access (bit 2) does not override this.
* The game downloads anonymously. It sends no `Authorization` header, and it has no mod.io OAuth token at runtime:
  tokens exist only in the creator email-auth and upload flows. "Subscribing" is local only, with no mod.io
  `/subscribe` call. Every in-game download of 6106253, 6055676 and 5199871 therefore returns `404, error_ref 14000`.
* The dashboard download works because the browser session belongs to a game-team member.
* The game uses the correct game-specific host `g-10012.modapi.io`. The legacy `api.mod.io` returns 404 with a
  deprecation message.
* **Not a UE 5.9 regression.** `ZeroPay_HTTPEngine.cpp` and `ZeroPay_ModEngine_Download.cpp` are unchanged since
  UE 5.5. The same 404 occurs outside Unreal, in the editor and on every platform (Windows, Android, Linux server),
  because the download path is shared.
* **Repair options, awaiting the user's decision:**
  1. Get the game accepted or live on mod.io. This needs no code change.
  2. Have players authenticate with mod.io (an OAuth token issued via the game API key, e.g. a Steam, EOS or Oculus
     token exchange). Send `Authorization: Bearer` on the download request, sent to the API host only, and/or perform
     real mod.io subscriptions.
* Boost is **not** involved. The UE 5.5 Boost DLLs were engine USD/Boost runtime dependencies. The 5.9 executable
  imports no Boost or zip library. Windows and Android unzip with the header-only `miniz_cpp`; Linux runs the system
  `unzip`.

### Diagnostics added (C++, rebuild required; behaviour unchanged)
`ZeroPay_HTTPEngine.cpp` → `ZeroPayModioDiagnostics::LogRequestFailure`, called on non-2xx or transport failure in
`GetModioFiles`, `GetModioModInfo` and `DownloadFile`. It logs:
* the mod and file IDs parsed from the URL path;
* transport result, `EHttpFailureReason`, HTTP status, content type and received bytes;
* mod.io `code`, `error_ref` and `message` (only from small JSON bodies, with URLs removed and at most 160
  characters).

It never logs the URL, the API key, tokens, the hash or the raw body.

### Separate issues (not the root cause)
* **Blueprint divide-by-zero** (`BPO_ModioEngine`, download progress): progress divides by a content length of 0
  when the response carries no `Content-Length`, as with the 404 body. The division needs a zero guard.
* **Extraction attempted after a failed download:** `BPO_ModioEngine` calls `UnzipFileAsync` even when
  `DownloadFile.OnFinish` reports failure, which produces the misleading "ZIP file does not exist". The unzip should
  be skipped when the download fails.
* **Retries:** 4 immediate subscription retries plus 3 update retries happen within about 3 seconds, with no backoff.
* **Pre-existing download robustness:** the whole ZIP is buffered in memory (`GetContent`, then `SaveArrayToFile`;
  mod 6055676 is 527 MB). Progress is passed as `int32`. A single shared temporary path `Saved/DownloadedFile.zip` is
  used for every mod.
* **Mod content version:** all uploaded mod files date from 2026-10, so they are UE 5.5 cooks. They need a UE 5.9
  recook for every platform once downloads work (unverified, since no archive was obtained).
* Leftover `Saved/Mods/<id>/state.json` (`file_id 0`) and `logo.png` stubs from the failed subscriptions.

### VRE grip script async-loading ensure (read-only investigation; VRE not modified)
* `Ensure condition failed: IsInGameThread()` at `Engine/Private/Tickable.cpp:140` fires once per launch.
* Call chain: `UVRGripScriptBase::UVRGripScriptBase` (`VRGripScriptBase.cpp:34`) → `UGS_Default` → `UGS_GunTools` →
  the `UZeroPay_GunTools_r1` CDO, created on the async loading thread while a Blueprint class is serialised.
* `UVRGripScriptBase` inherits `FTickableGameObject` and uses its default constructor. In UE 5.9 that defaults to
  `ETickableTickType::NewObject`, and the new ensure requires game-thread construction. The engine's own advice:
  construct with `FTickableGameObject(ETickableTickType::Never)` and call `SetTickableTickType` after initialisation.
  (`GetTickableTickType()` already returns `Never` for CDOs, so the CDO itself never ticks.)
* **Impact:** non-fatal. A crash-report folder is written for each launch, and there is a theoretical race in tickable
  registration.
* **Fix (deferred; VRE change):** check whether upstream VRE for UE 5.6+ already changed this. Otherwise apply the
  engine-recommended constructor change in `VRGripScriptBase.h/.cpp` and re-apply it on VRE upgrades, as for the
  slider changes.

### `LibOVRPlatformImpl64_1.dll` (MetaXRPlatform, Windows)
* The game executable delay-loads `LibOVRPlatformImpl64_1.dll`. The plugin ships only the import library, and the DLL
  is not staged in the package.
* On the development PC it resolves from `C:\Program Files\Meta Horizon\Support\oculus-runtime\`, and
  `ovr_PlatformInitializeWindows` succeeds.
* **Risk:** on PCs without the Meta Horizon (Link) software, for example SteamVR-only users, Oculus Platform
  initialisation may fail or fault at the first delay-loaded call.
* **Test:** run the packaged game on a PC without Meta Horizon. Do not stage the DLL without checking Meta's
  redistribution terms.

## First UE 5.9 Linux dedicated server package (2026-12-16)

* **Command:**
  ```
  BuildCookRun -target=ZeroPayVRServer -server -noclient -serverplatform=Linux -serverconfig=Development
  -nocompileeditor -build -cook -stage -package -pak -compressed -prereqs -CrashReporter -archive
  -archivedirectory=I:\GameDev\Builds\LinuxServer_Dev_UE59 -unattended -utf8output -nop4
  ```
  * The toolchain is v26_clang-20.1.8-rockylinux8, and Turnkey VerifySdk reports Valid.
  * The UE 5.5 baseline was `LinuxServerCookInConsole.bat`, which built DebugGame and archived straight into the
    deploy share.
* **The first attempt failed** with a transient crash of clang 20.1.8 (`0xC0000005` in the "Remove Redundant
  DEBUG_VALUE" pass) on the engine's `Module.PhysicsControl.cpp`, under heavy parallel compilation. The same unit
  compiled cleanly twice in isolation, and an unchanged rerun succeeded. No source was changed. If it recurs, rerun,
  or lower the UBT parallelism.
* **The rerun succeeded:** cook of 6,701 packages with 0 errors, UAT exit code 0, and a pak of 15,125 entries. The pak
  has no `/Game/NEW`, `/Game/ZeroPayMods`, `/Game/CodZombies`, ToolsetRegistry or MetaXR content.
* **Binary:** an x86-64 ELF that needs at most GLIBC 2.28 (Ubuntu 22.04 has 2.35). `libsteam_api.so` and
  `libEOSSDK-Linux-Shipping.so` resolve via RPATH inside the package.
* **Archive layout:** UE 5.9 archives flat into `-archivedirectory`, without the `LinuxServer/` subfolder UE 5.5
  created. The VM share `/media/sf_LinuxServer` is `I:\GameDev\ZP_Bin_LinuxServer\LinuxServer`, so deploy into that
  folder.
* **Launch name:** the Development build starts `ZeroPayVRServer`, not `ZeroPayVRServer-Linux-DebugGame`.
  `ZeroPayVRServer.sh` is regenerated accordingly.
* **Deployment script:** `Saved/PackagingDiagnostics_LinuxServer_2026-12-16/deploy_linuxserver_ue59.sh`. It moves the
  UE 5.5 deployment to a backup, then restores `ServerSample.json` and `Saved/Config`. The UE 5.5 mod paks are not
  carried over.
* **Stale UE 5.5 output** (LinuxServer cook, staging, DebugGame binaries, Boost `.so`) was moved to
  `I:\GameDev\Backups\ZeroPayVR_UE55_LinuxServerCookStage_2026-12-16\`.

## First UE 5.9 Quest 3 (Android ASTC) Development package (2026-12-16)

* **Command:** `BuildCookRun -target=ZeroPayVR -platform=Android -cookflavor=ASTC -clientconfig=Development
  -nocompileeditor -build -cook -stage -package -pak -compressed -prereqs -CrashReporter
  -AdditionalCookerOptions=-PACKAGE=/ZeroPayMod/Oculus/GameInstanceSupport/BP_ZP_GameInstance_OVR_r1 -archive
  -archivedirectory=I:\GameDev\Builds\Android_ASTC_Dev_UE59 -unattended -utf8output -nop4`
  * NDK r27c, SDK build-tools 36 (compileSdk 36), Java 21. Turnkey VerifySdk reports Valid.
* **The Quest game instance must be passed as an explicit cook root for Android.**
  * `BP_ZP_GameInstance_r1` loads `/ZeroPayMod/Oculus/GameInstanceSupport/BP_ZP_GameInstance_OVR_r1` by soft class path
    at runtime (`MakeSoftClassPath` → `LoadClassAsset_Blocking`), so the cooker never discovers it by reference.
  * `Config/Android/DefaultGame.ini` (`AdditionalAssetDirectoriesToCook`) has no effect:
    `AdditionalAssetDirectoriesToCook` is not a UE 5.9 setting, and `DefaultGame.ini` is not a platform layer (that
    would be `AndroidGame.ini`).
  * A platform-layer `DirectoriesToAlwaysCook` is also ignored, because the cooker reads `DirectoriesToAlwaysCook`
    from the host (Windows editor) packaging settings only.
  * Without the explicit cook root the asset is silently missing on Quest, and Meta ID/nonce → EOS login breaks.
  * The asset is deliberately not cooked for Windows or the Linux server.
* **Result:** full fresh cook of 6,702 packages with 0 errors, UAT exit code 0. The APK
  `ZeroPayVR-arm64.apk` (850 MB) embeds the pak as `assets/main.obb.png` (`bPackageDataInsideApk=True`; no separate
  OBB).
* **APK details:**
  * Package `com.GingerNinja.ZeroPayVR`, versionCode 7, arm64-v8a only.
  * `minSdkVersion` is raised automatically from 25 to 32 (UE 5.9 NDK API level 32). `targetSdkVersion` stays 32.
  * Supported devices: quest2, questpro, quest3, quest3s. Includes RECORD_AUDIO and INTERNET.
  * Signed with the Android debug certificate, the same certificate as the UE 5.5 Quest APK, so it updates in place.
  * zipalign with 16 KB alignment passes. `libEOSSDK.so` (EIK SDK) has 4 KB LOAD alignment, which is fine on Quest and
    only matters for Google Play on 16 KB-page devices.
* **Do not use the generated `Install_ZeroPayVR-arm64.bat` to update a device.** It uninstalls the app and deletes
  `/sdcard/UnrealGame/ZeroPayVR` (saved data, downloaded mods). Use `adb install -r`.
* **Security (superseded 2026-12-16):** the release keystore and every EOS/mod.io/AFS credential were in the public
  repository. They are now treated as compromised, moved to git-ignored local config, the keystore untracked and
  retired. See `Docs/Credentials.md` (rotation pending approval).
* UE 5.5 Android outputs (about 31 GB) were moved to `I:\GameDev\Backups\ZeroPayVR_UE55_AndroidBuildOutputs_2026-12-16\`.

## UE 5.9 runtime validation results (recorded 2026-12-16, reported by the user)

| Test | Build | Result |
|---|---|---|
| Windows desktop and PCVR runtime, Steam authentication | Win64 Development package (2026-12-15) | Passed |
| Mod subscription and download | Packaged Windows | Passed after the mod.io game-profile issue was resolved outside the project. UE 5.5-cooked mods still need UE 5.9 recooks (deferred). |
| Linux dedicated server start | LinuxServer Development, deployed to `I:\GameDev\ZP_Bin_LinuxServer\LinuxServer` | Passed |
| Windows client → UE 5.9 Linux dedicated server | Win64 + LinuxServer | Passed |
| Native Quest 3 runtime, without Link | Android ASTC Development APK (`I:\GameDev\Builds\Android_ASTC_Dev_UE59\ZeroPayVR-arm64.apk`) | Passed |
| Quest 3 → UE 5.9 Linux dedicated server | Android ASTC + LinuxServer | Passed |
| Quest 3 microphone voice heard on the Windows client | Android ASTC + Win64 (EIK voice) | Passed |

New issue found during these tests: a departed player's pawn stays in the world (deferred item 6 under
"Runtime validation checkpoint").

### Regression test of the final packages (2026-12-16, reported by the user)

The packages rebuilt after restoring the UE 5.5 plugin customisations (`UnrealEngine_Customisations.md` P1–P4) passed
runtime regression testing on Windows, native Quest 3, Linux dedicated server connectivity and voice. Individual edge
cases from the suggested test list (for example FindSessionByID before EOS login, or a controller lost during logout)
were not separately confirmed and remain untested.

## Credential handling (2026-12-16) – open items

See `Docs/Credentials.md`. Mechanism implemented and preflighted; not yet built, committed or pushed.

* **Rotation:** done 2026-12-17 (`Docs/Credentials.md` §7), including deletion of the `VoiceArtifact` EOS client and a
  new release key (`zeropayvr-upload-v2.jks`, signing test passed). Still open: Meta dashboard key-hash check, mod.io
  test OAuth tokens, retiring the unused first upload key, least-privilege review of the EOS client policies.
* **Voice room tokens:** moved to the dedicated server on 2026-12-17 (`Docs/Credentials.md` §2a). Server policy
  verified, packaged validation passed and the `VoiceArtifact` client deleted (2026-12-17). Secure transport is **release-blocking**
  (accepted for development/trusted-network testing only, user decision 2026-12-17; below).
* **Public git history** still holds the old values. Optional history rewrite (filter-repo + force push) after
  revocation: user decision.
* The ZeroPayMod mod.io key change (`ZeroPayModIO::GetApiKey()`) was compiled into the 2026-12-17 packages; mod.io
  worked in the packaged runtime test.

## Voice: dedicated-server tokens (2026-12-17)

Supported architecture for the current release baseline: EOS voice chat in **dedicated-server games only**, with room
tokens issued by the server (`Docs/Credentials.md` §2a). Changes: ZeroPayMod `Voice/ZeroPay_VoiceTokenService.*` and
`Voice/ZeroPay_VoiceAuthComponent.*` (new; Build.cs + `.uplugin` dependencies `EIKSDK`, `EIKShared`,
`EOSIntegrationKit`, `VoiceChat`, `CoreOnline`), `BP_ZP_PlayerController_r1` (component `ZeroPayVoiceAuth` added; `SpawnPawn` server branch authorises
the room; the voice login uses the EOS Product User ID; `GetPublicIP` → `EOSRoomToken` replaced by
`RequestVoiceRoomCredentials`), EIK P5/P6 (`UnrealEngine_Customisations.md`), `VoiceArtifactName=ClientArtifact`.

Found during the audit (fixed by this change):

* The room name was the literal `Test123` for every server in the deployment, so players on different servers shared
  one voice room. Now `Test123-<per-server-process id>`.
* The voice login used `NetworkPlayerName` (the Steam/Meta display name). EIK converts the login name to a Product
  User ID (`FEOSVoiceChatUser::Login`), so display names that are not a PUID failed or mismatched the token's
  participant ID. Now the EOS Product User ID, which is also what the positional `EIKVoiceChatSynthComponent` matches
  against `PlayerState` unique IDs.
* Every pawn (re)spawn reconnected voice (leave + rejoin, new token). Fixed (user requirement 2026-12-17): voice
  membership now belongs to the player's connection and authorised room, not the pawn. `AuthorizeVoiceChannel`
  returns false for the same room while the client holds delivered credentials or a request is in flight, so
  `SpawnPawn` does not call `ConnectVoiceChatEvent_OWNER`: no leave/rejoin, no new token. If credentials were never
  delivered (e.g. the client gave up), it re-prompts at most once per 30 s, so rapid respawning cannot exhaust the
  rate limit (2 s / 12 per 10 min). A changed room starts a new authorisation. Positional voice needs no rejoin:
  EIK resolves the speaker's pawn from `PlayerState->GetPawn()` on every audio frame.

Open:

* **Transport confidentiality — RELEASE-BLOCKING.** Dedicated-server traffic is unencrypted UDP (no `PacketHandler`
  AES-GCM / encryption-token handshake). The client's EOS ID token and the server-issued participant token can be read
  on the network path. User decision 2026-12-17: accepted risk for **development and trusted-network testing only**;
  packet encryption and network-driver changes deliberately not implemented now. Before any public release: review and
  implement secure transport, and protection against ID-token interception and replay (see "Deferred" below).
* The `VOIPTalker` component on `BP_ZP_VRCharacter_r1` is inert (EIK OSS has no voice interface); harmless, left.
* `UEIK_Connect_VerifyIdToken` (EIK Blueprint node) captures the SDK callback data pointer in an `AsyncTask`
  (use-after-free); not used – ZeroPay calls `EOS_Connect_VerifyIdToken` directly. Avoid that node.

Runtime validation 2026-12-17 (packages of 2026-12-17; user test + review of the server, Windows and Quest logs):

| Test | Result |
|---|---|
| Server start: `Voice token service started (dedicated server). Server credentials available.` | Passed |
| Windows and Quest: voice login with the EOS Product User ID, server-issued credentials, join of `Test123-<server id>` on the first attempt (one request each) | Passed |
| Two-way voice Windows ↔ Quest; positional audio and distance attenuation | Passed (user) |
| Quest standby (~21 s): RTC "broken Ping-Pong", EOS SDK conference reconnection to the same room in ~4 s, no new token request; voice resumed (user) | Passed |
| EOS identity verification, HTTP 401/403, rate-limit refusals | None logged (all are logged on failure; success is not logged) |
| No token, ID token, secret, `Authorization` value or response body in server, Windows or Quest logs (fingerprint + pattern scan) | Passed |
| Test 3 respawn (no deaths in the logs) and map travel (no server travel) | **Not tested** |
| Our component's rejoin after an error channel exit (new token): the SDK reconnected by itself, so this path did not run | Not exercised |
| Tests 4, 6–9 (disconnect during request, second server, listen server/standalone, spam, missing permission) | Not tested |

Voice regression tests (packaged; Windows PCVR, Quest 3, Linux dedicated server):

1. Two clients (Windows + Quest) on the Linux server: both hear each other; positional attenuation (`ATT_Voice`)
   follows the speaking pawn; mute/volume/transmit controls and voice activation behave as before.
2. Server log: `Voice token service started (dedicated server). Server credentials available.`; no token, ID token,
   response body or `Authorization` value in any client or server log (search for `participant`, `eyJ`, `Bearer`).
3. Respawn: die and respawn repeatedly (also rapidly): voice stays connected without a leave/rejoin; the server logs
   no new token request; positional audio follows the new pawn. Map travel: voice reconnects to the new server
   room; the old room is left (`DisconnectVoice`); no duplicate joins.
4. Disconnect a client while its request is pending (quit during spawn): server logs no delivery, no crash.
5. Kill the client's network briefly (or stop the RTC connection): the client requests a new token and rejoins.
6. Second Linux server instance (or restart): players on different servers do not hear each other.
7. Listen-server host and standalone game: gameplay works; voice is simply unavailable (client log: "Voice
   unavailable: not connected to a dedicated server."), no errors that block play.
8. Spam: repeated requests within 2 s are refused and retried with back-off; no server-side request storm.
9. Remove the server's `createRoomToken` permission (or use a wrong server secret) on a test deployment: server logs
   `HTTP 403`/`401` only, clients report voice unavailable, gameplay continues.

## Deferred: listen-server sessions and voice (recorded 2026-12-17, not started)

Listen-server multiplayer must keep working, but these are explicitly deferred (user decision 2026-12-17):

1. **Packaged listen-server session support and EOS session discovery** – not investigated for UE 5.9 packages.
2. **Internet connectivity and NAT traversal for packaged listen servers** (EOS P2P relay vs direct IP).
3. **Secure EOS lobby-managed voice for listen servers** (EOS lobby RTC rooms: the lobby owner/backend manages the
   room, so no client ever needs a token-minting secret). Until then listen-server games have no voice.
   `Content/VRE/Level/ServerMenu/3DMenu.uasset` already references the EIK session setting `bUseLobbiesVoiceChat`.
4. **Secure network transport (RELEASE-BLOCKING).** Dedicated-server connections are unencrypted; EOS ID tokens and
   voice participant tokens cross the network in clear. Accepted for development and trusted-network testing only
   (user decision 2026-12-17). Before any public release: UE packet encryption (or equivalent) for dedicated-server
   connections, plus a review of ID-token interception and replay (e.g. bind the ID token to the connection, short
   lifetime, nonce). Not started; no network-driver change made.
5. **Community-hosted dedicated servers: secure credential provisioning (recorded 2026-12-17, not started).**
   Community-hosted dedicated servers are intended in future. Today the Linux server package embeds the trusted-server
   EOS client (`ServerArtifact`, `Config/DedicatedServerEngine.ini`, staged into the server pak), so **every Linux
   server package is a private development build** and must never be given to third parties. Before community
   hosting: no shared server secret in distributed server builds. Options to evaluate: per-operator EOS clients issued
   and revoked by us, a ZeroPay backend that issues voice tokens and verifies servers, or EOS lobby-managed voice.
   Also needed: operator registration/revocation, rate limits per operator, and audit of which server issued which
   token.
