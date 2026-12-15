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
5. **Outstanding EIK technical debt.** Items 1–6 above are all still open, notably:
   * P1 #1 — voice-chat routing on the RTC audio thread;
   * P1 #2 — async node lifetime and delegate bindings;
   * P2 #3 — unsafe `*_Release` functions;
   * P2 #4 — small leaks.

   Packaged multiplayer and voice tests on Quest and the Linux server are the first real exposure of P1 #1.
