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

1. **Dead TDM players do not respawn.** Superseded by TDM-2 below (it happens every time; root cause found
   2026-12-21). The notes below are the original record.
   * Reported intermittently during TDM PIE testing; no reliable reproduction yet.
   * Suspects:
     * the human player's death → respawn chain in `BP_TDM_GameMode` and `BP_ZP_VRCharacter_r1`;
     * timer or `DoOnce` state surviving a death;
     * a respawn request issued before the old pawn is fully unpossessed.
   * The bot guard does **not** touch player respawning.
   * Next step: capture server and client logs around a failed respawn (controller, pawn, possession state,
     game-mode respawn calls) before changing anything.
2. **Bullet spawn collision warnings.** (2026-12-26: measured during TDM-3; **not** the cause of the missing bot
   damage. In PIE only about 57 rejected spawns were logged against several thousand bot shots; the server's bot
   bullets that do spawn fly and hit their targets. Still open as a minor shot-loss / log-noise issue.)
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
7. **Editor mod.io plugin: creating a mod with an invalid image gives no useful error (recorded 2026-12-21; not
   investigated).**
   * In the editor mod.io plugin, creating a mod with an invalid image (wrong height/width, etc.) fails, but the error
     is either not reported to the user or is cryptic.
   * Expected: a clear message saying the image was rejected and why (for example the required dimensions or size).
8. **Character animation Blueprint reads its destroyed owner (recorded 2026-12-26; framework; not investigated).**
   * `ABP_ZP_Character_UE5` logs "Attempted to access BP_TDM_PlayerCharacter_Desktop_C_n via property
     CallFunc_TryGetPawnOwner_ReturnValue_1, but ... is not valid (pending kill or garbage)" (graph `IsValid`, Execute
     Ubergraph) every time a character is replaced: the spawn swap at join, death, respawn. About 440 lines per
     character in a 5-minute PIE match.
   * Pre-existing: already in the first baseline PIE run of 2026-12-26 (18:39), before any TDM-2/3/4 edit.
   * Seen with the TDM desktop characters in dedicated-server PIE; VR characters and CODz not checked. No functional
     effect seen so far (log noise, some per-frame cost while it lasts).
   * Next step when picked up: check whether the anim instance outlives its mesh/owner (e.g. a leader-pose or copied
     mesh) and where `TryGetPawnOwner` is cached in the event graph.

9. **Player hits: the client's visual bullet decides, not the server bullet (recorded 2026-12-26; framework; existing
   design, not to be redesigned now).**
   * A player's shot spawns a visual bullet on the shooter's client and a server bullet; only the owning client's
     visual bullet claims a hit (`EscaluateClientHitToServer`), the server bullet never applies player damage. The two
     can disagree: in a listen-server PIE test the host's visual bullet hit a wall while the server bullet of the same
     shot hit an enemy bot, so no damage was applied (the reverse, damage the server bullet would not confirm, is
     equally possible). Bot shots are not affected (server-authoritative since TDM-3).
   * Related: the client's hit claim is trusted (TDM-3 security note); both belong with the lag-compensation/rewind
     work. Not a double-damage path.
10. **Custom lobbies / mod lifecycle: deferred parts and pre-existing findings (recorded 2026-12-27).** Details in
    `Docs/ZeroPay_CustomLobbies_ModLifecycle.md` section 9. Deferred: clients cannot fetch an older pinned file by
    `file_id` (a version mismatch is reported instead); no lobby rotation scheduler; the hosted-session lobby choice is
    an unstyled run-time combo box. Fixed in the 2026-12-27 focused review (section 10 of that doc): Linux paks for
    Windows listen hosts, "latest file" selection, the category flag helpers, lost `category_flags`. Still open:
    `date_updated` in `state.json` is the local install time (so older installs without a `file_id` stay
    "unverified" until reinstalled). Fixed afterwards (section 10.3c): paks mounted only for a failed transition are
    released. Deferred by decision: configurable lobby-specific settings (must be separate from gameplay settings).
11. **Installed-mod type filter compares enum names with combo labels (recorded 2026-12-27; pre-existing; not
    repaired).** The workshop's installed-mod filter compares `EUGCTagCategory` names (`FullMod`, `GameMode`,
    `CharacterBodyLayout`) with the type combo labels / mod.io tag names (`Full-Mod`, `Game-Mode`, `BodyLayout`), so
    those types never match locally. Categories whose name and label are equal (`Lobby`, `Level`, `Weapons`, …)
    work. The mod.io query side (`tags=<label>`) is correct.
12. **No mod.io tag for "Full-Mod (supports GM override)" (recorded 2026-12-27; pre-existing; not repaired).**
    `EUGCTagCategory::FullModCustomGM` has the display name "Full-Mod (supports GM override)", which is not an option
    in mod.io's `FullMod` tag group. Submitting a mod with that flag sends an unknown tag (`tags[]`), which mod.io may
    reject, and installed mods can never get that flag from mod.io tags. Fix options: add the tag option on mod.io, or
    map the category to an existing tag. Not in the scope of the lobby work.

### TDM gameplay issues (UGC 5199871) – priority list (recorded 2026-12-21; TDM-1/2/5 in progress 2026-12-26)

All TDM issues are grouped here, in the proposed order of investigation.

| Priority | ID | Issue | Status (2026-12-26) |
|---|---|---|---|
| 1 | TDM-1 | Late-joining players are not spawned | **Open.** Active-phase joins spawn in dedicated-server PIE; a join after the match ends got a spectator forever (phase 3 never ended; the TDM-5 return to lobby, built 2026-12-27, now ends it). VR late join and the user's original failure still unconfirmed. |
| 2 | TDM-2 | Dead players never respawn | **Fixed; validated in packaged builds 2026-12-27 (Windows client, Linux dedicated server).** Quest 3 verification outstanding. |
| 3 | TDM-3 | Bots' bullets cause no damage | **Fixed; validated in packaged builds 2026-12-27 (Windows client, Linux dedicated server)**: bot damage, friendly-fire policy, enemy-only targeting, scoring. Quest 3 verification outstanding. |
| 4 | TDM-4 | Check that bots simulate reloading | **Fixed; validated in packaged builds 2026-12-27 (Windows client, Linux dedicated server).** Quest 3 verification outstanding. |
| with 1–2 | TDM-5 | Framework "end level" API for mods | **Return to lobby built 2026-12-27; passed multiplayer PIE testing (dedicated and listen server). Packaged PAK lifecycle verification (real cooked paks, mod.io downloads, packaged clients) outstanding.** TDM's `TimeLimit` end reason left for a future TDM update (user). |

**Test method (2026-12-26).** Multiplayer PIE in the editor: Play As Client (dedicated server in-process), 2 clients,
one process, `LVL_GM_TDM_TestHarness`, PIE config options from `BuildPIEConfigOptions` (bots on, 5 min match). PIE
clients have no headset, so they exercise the **desktop** path only. Driven through Unreal MCP Python:
* death: `GameplayStatics.ApplyPointDamage(pawn, 500)` on the server world;
* late join / disconnect: `open 127.0.0.1:17777` on a client world (the client leaves and joins again as a new
  player, which is exactly a late join);
* state read from the server world: match phase and timers, each human `PlayerState` (`TeamIndex`, `Health`), pawn
  class, nearest `BP_TDM_PlayerStart` and its team, `DisableMovement`, and a count of non-bot pawns (to catch
  duplicates or leftovers).
Scripts are not kept in the repository.

Seen during these runs, not caused by these changes: the `ABP_ZP_Character_UE5` "TryGetPawnOwner ... not valid"
errors, now recorded as its own issue (deferred item 8 above).

* **TDM-1: late-joining players do not appear to be spawned.** (TDM)
  * Phases (`ENUM_TDM_MatchPhase`): 0 server warm-up, 1 match warm-up, 2 match active, 3 match end.
  * A join during phase 2 runs `BP_TDM_PlayerController` `BeginPlay` → `MatchWarmupPhaseEvent` (switch to the TDM
    character classes, `DestroyAndRespawnPawns`) → `MatchMainPhaseEvent`. The 17:30 Quest join on 2026-12-21 (server
    `GameDuration` 20 min) followed this path and spawned a `BP_TDM_PlayerCharacter_VR`.
  * PIE 2026-12-26 (desktop, dedicated server): **initial spawn** correct for both players (teams 0 and 1, each 40 uu
    from a spawn point of its own team, movement enabled). **Late join in phase 2: 5 of 5 joins spawned** a
    `BP_TDM_PlayerCharacter_Desktop` at a spawn point of the assigned team, no leftover pawns.
  * Desktop team assignment re-checked: the earlier suspicion (desktop characters get no team or team spawn point) is
    **ruled out** by the PIE run above, not just by the class hierarchy.
  * **Confirmed defect: phase 3 never ends.** `BP_TDM_GameMode.PerSecondTimerEvent` counts `EndTimeout` down and then
    does nothing (PIE: `EndTimeout` reached −74 and kept falling). A player who joins then gets the spectator pawn and
    no team (`BeginPlay` has no phase-3 branch). With a 20 min match every join from about 20 minutes after map load
    hits this. Fixing it needs the TDM-5 consumer: TDM will call `RequestLevelEnd` when `EndTimeout` reaches 0.
  * Not reproducible in PIE: the VR path (no headset). A VR client waits in `AttemptHMDTrackingEvent` until the headset
    reports valid tracking before the server spawns anything, so a Quest that is not being worn (proximity sensor) or
    is not tracking at join will not spawn until it is. This is a candidate for the user's original failure, not
    confirmed.
  * Reproducible packaged test (to run once the fixes are in): dedicated server on the TDM map; (a) join in phase 2
    from Quest, PCVR and desktop, one at a time, at least 1 minute after map load; (b) join after the match has ended;
    record time since map load, platform and whether a TDM character appears.
* **TDM-2: dead players never respawn** (every time). Deferred item 1 above. (Framework hook + TDM logic)
  * Root cause (graphs and PIE): `BP_ZP_VRCharacter_r1` "Damage EventGraph" → `ReceivePointDamage` →
    `BP_ZP_PlayerState_r1.ReduceHealth`; on death the character calls the controller's `RespawnSpectator_SERVER`,
    which destroys the character and possesses a spectator at the death location. Nothing tells the game mode. PIE
    2026-12-26 reproduced it: after a death the player stayed a `BP_ZP_DesktopSpectator_r1` (team kept, health
    regenerated) until the end of the match.
  * Existing extension points checked, none is a death notification: dispatchers `BP_ZP_GameMode_r1.OnCharacterSpawned`
    (fires on every possession, including the spectator at join, with a null character for spectators),
    `BP_ZP_PlayerController_r1.OnPawnSpawned` (only from `SpawnPawn`, not from `RespawnSpectator_SERVER`),
    `BP_ZP_VRCharacter_r1` climbing dispatchers, `BP_ZP_PlayerBot_AIController.OnBotDeath` (bots only); no C++ delegate
    in the module. Inferring a death from "a spectator was possessed" would also fire at join and on phase changes.
  * Fix, framework (C++, `AZeroPay_GameMode_r1`, additive): `NotifyPlayerDied(Player, DeadPawn, Killer, DamageCauser)`
    (BlueprintAuthorityOnly) broadcasts `OnPlayerDied` once per dead pawn (repeat calls for the same pawn are
    ignored). Called from the `BP_ZP_VRCharacter_r1` "Damage EventGraph" death branch **after**
    `RespawnSpectator_SERVER` (Get Game Mode → Cast To ZeroPay_GameMode_r1 → NotifyPlayerDied(ZPPlayerController,
    self, InstigatedBy, DamageCauser)), so a listener can never respawn before the spectator swap. Built and wired
    2026-12-26; backup of the character in the same backup folder.
  * Fix, TDM (done 2026-12-26, saved, backups in `I:\GameDev\Backups\ZeroPayVR_TDMRespawn_2026-12-26`):
    * `BP_TDM_PlayerController`, new graph page "Respawn": `RequestRespawn(Delay)` (one pending respawn at a time,
      only in phases 1–2), `RespawnTimerEvent` (re-checks the phase and that the pawn is still not a TDM character,
      restores `Health` to `MaxHealth`, then the join path `MatchWarmupPhaseEvent` (+ `MatchMainPhaseEvent` in phase 2)),
      `CancelPendingRespawn`; `MatchEndPhaseEvent` now calls `CancelPendingRespawn`; variable `RespawnTimerHandle`.
      Disconnect and level travel need nothing extra: the timer belongs to the controller, which is destroyed.
    * `BP_TDM_GameMode`: variable `RespawnDelay` (Integer, default 5; integer so it can later become a lobby option);
      new function `ObtainTDMSpawnInformationForPlayer(PlayerState)` used by `PlayerHasSpawnedEvent`: a player that
      already has a team keeps it and gets a spawn point of that team; new players are balanced as before. Before
      this, every spawn re-balanced the team, so a respawn could change team.
    * `BP_TDM_GameMode`, new graph page "Respawn": `ZeroPayStartPlay` binds `OnPlayerDied` → `PlayerDiedEvent` →
      the player's `BP_TDM_PlayerController.RequestRespawn(RespawnDelay)`.
  * PIE results 2026-12-26 with the full chain (real damage → `NotifyPlayerDied` → `OnPlayerDied` → respawn):
    * 5 death/respawn cycles on both players: one `[PlayerDied]` log line, one "Respawn scheduled" and one respawn
      5 s later each time; same team, team spawn point, health 100, movement enabled, one TDM character per player.
    * Three hits on the same character in one frame: one notification, one respawn, no extra pawn.
    * Late join in phase 2 after the change: spawned normally.
    * Disconnect while a respawn was pending: no respawn for the old controller, the player rejoined once, no leftovers.
    * Death in the match-end phase: "Match not running, no respawn"; the player stays a spectator for the scoreboard.
    * Death just before the match end (full chain, real damage, 2026-12-26 19:23): killed with 3 s of the match left.
      One `[PlayerDied]`, "Respawn scheduled" in phase 2; phase 3 started before the 5 s were up; **no respawn**
      ("Respawning player" never logged). 12 s and 37 s later the player was still a spectator (team kept, one TDM
      character in the world, the other player's); exactly one `[LevelEnd]` request.
  * Earlier PIE results 2026-12-26 (respawn requested by script before the C++ was built): 4 death/respawn
    cycles: each respawned after the 5 s delay as `BP_TDM_PlayerCharacter_Desktop`, same team, team spawn point,
    health 100, movement enabled, exactly one TDM character per player, spectator destroyed. A duplicate request was
    refused ("Respawn already pending"). Disconnect while a respawn was pending: no respawn fired for the old
    controller, the rejoining player spawned once, no leftover pawns. `MatchEndPhaseEvent` with a respawn pending: no
    respawn.
  * Not changed (user instruction): `ReduceHealth` sets `IsDead` to **false** on death and health regenerates
    (+5 every 0.25 s). CODz (UGC6005574) also uses these members. CODz never binds `OnPlayerDied`, so it is unaffected.
* **TDM-5: end-level API.** (Framework)
  * Built (C++, `AZeroPay_GameMode_r1`, 2026-12-26): `RequestLevelEnd(Reason)` (BlueprintAuthorityOnly; reasons
    Completed, TimeLimit, ScoreLimit, Aborted; repeat calls ignored), `BeginLevelEndTransition()` for the consumer,
    `IsLevelEndRequested`, `GetLevelEndState` (Running → EndRequested → Completing), `GetLevelEndReason`, and the
    `OnLevelEndRequested` dispatcher. With nothing bound it logs a warning that the server stays on the level.
  * (Superseded 2026-12-27 by the return-to-lobby consumer below.) **Requesting is not completing.** Until a
    framework consumer binds `OnLevelEndRequested` and moves the server on, the match-end hang (TDM-1) remains. No travel or restart has been added; the consumer's design is pending a
    decision with the user. Candidates seen: `BP_ZP_ServerLogic` (`AttemptServerTravelEvent`, `ExecuteLobbyMigration`,
    `OnServerTravel`) and the empty `BP_ZP_GameMode_r1.ResetToLobby` function.
  * TDM calls `RequestLevelEnd(TimeLimit)` when `EndTimeout` reaches 0 (`PerSecondTimerEvent`, phase-3 branch; it
    keeps calling every second and the repeats are ignored). PIE 2026-12-26: exactly one "[LevelEnd] Level end
    requested (TimeLimit)" line and the "no framework consumer" warning; the server stayed on the level as expected.
  * **Agreed direction (user, 2026-12-26), not built:** the mod only announces that its match has ended (the
    existing `RequestLevelEnd`); the framework or the server configuration decides what happens next: return to the
    lobby, restart the level, or rotate to the next map. No automatic travel or restart until that consumer is designed.
  * **Investigation 2026-12-27 (read-only; proposal awaiting the user's decisions, nothing changed):**
    * Lobby → mod: `BP_ZP_ServerLobbyLogic.LaunchGame_SERVER` → `BP_ZP_ServerLogic.ExecuteLobbyMigration` (verify,
      download and mount the mod paks plus dependencies) → `AttemptServerTravelEvent` (validate the mod's level;
      `OnServerTravel` → lobby `TravelEvent_SERVER/MULTICAST`: travel info stored in the game instance, clients mount
      the paks or go to the main menu to download; `GI.RegisterGameModeConfigOptions`; `GI.ModIDs`; 3 s; then
      `ServerTravel(level, absolute)`). Travel is **non-seamless** (`bUseSeamlessTravel` false in
      `BP_ZP_GameMode_r1` and TDM): clients reconnect; the EOS session survives and `BP_ZP_ServerLogic` only updates
      its published properties on the new map. Listen servers host the same lobby map (`?listen`) and use the same path.
    * Way back today: only error paths. `GI.ResetServer(Mods, Delay, ShouldTravel)` unmounts the paks first, waits,
      then `ServerTravel("LVL_Server_Lobby_Office")`. `BP_ZP_GameMode_r1.ResetToLobby` is **empty**; it is called
      after 2 minutes when a level never calls `InitialiseZeroPayVR` (so that fallback does nothing either).
      Nothing binds `OnLevelEndRequested`.
    * Cleanup gaps for a return to the lobby: `GI.TravelModDownloadRequired`/`TravelModIDs` stay set
      (`ClearTravelInformation` runs only on a network error), so the lobby would run the mod's InitUGC objects
      again (`ZeroPayInitGameMode` → `ExecuteMountedUGCInitObjectsEvent`); `GI.ModIDs` stays set, so the lobby session
      would still advertise the mod (`BuildModSessionSettings`); mod paks stay mounted on server and clients, and
      `MountPakFiles` has no already-mounted check (the next match would mount them twice; the engine's `Mount`
      does not reject duplicates). Unmounting while the mod level is still loaded (as `ResetServer` does) risks
      failed loads, so it belongs after arrival in the lobby. The lobby settings actor is recreated with defaults
      (the last config options survive only in the game instance).
    * TDM: phase 3 shows the scoreboard (`MatchEndPhaseEvent`), counts `EndTimeout` down, then calls
      `RequestLevelEnd(TimeLimit)` once per second (repeats ignored). No TDM change is needed for the transition.
  * **User decisions (2026-12-27):** return to the lobby only for now (keep room for same-map restart and map
    rotation); restore the previous lobby selection; keep the full map change with reconnect (no seamless travel); no
    extra delay after the mod's own countdown; release the previous mods on server and clients when safe; leave TDM's
    incorrect `TimeLimit` reason for a future TDM update. No TDM change was made.
  * **Built 2026-12-27 (framework only; backups of the four Blueprints in
    `I:\GameDev\Backups\ZeroPayVR_TDM5LevelEnd_2026-12-27`, C++ originals in git):**
    * C++ `AZeroPay_GameMode_r1`: `RequestLevelEnd` refuses calls without authority, broadcasts `OnLevelEndRequested`
      and then calls the new native event `HandleLevelEndRequested(Reason)` (BlueprintAuthorityOnly; the C++ default
      only logs that the server stays on the level). Only the first request reaches it. New pure helpers
      `GetServerLobbyMapName()` (short name of the project's Server Default Map, `LVL_Server_Lobby_Office`) and
      `IsServerLobbyLevel()`.
    * `BP_ZP_GameMode_r1`, graph page "LevelEnd EventGraph": `HandleLevelEndRequested` = the level-end **policy**.
      Ignored unless the world is a server and not standalone (`IsServer` and not `IsStandalone`: dedicated and
      listen servers, including the editor's in-process PIE server); ignored in the server lobby itself (no travel
      loop); otherwise `BeginLevelEndTransition()` (state Completing) → `GI.ReturnToLobby()`. Same-map restart or
      rotation would be chosen here later. `ResetToLobby` (the 2-minute fallback for a level that never calls
      `InitialiseZeroPayVR`, empty before) now calls `RequestLevelEnd(Aborted)`, so it uses the same single path.
    * `BP_ZP_GameInstance_r1`:
      * Saved lobby selection, kept apart from the travel state: `HasSavedLobbySettings`, `SavedLobbySettings`,
        `SavedLobbyConfigOptions`, set by `SaveLobbySelections(Settings, Options)`.
      * `ReleaseTravelMods()`: queues the release of every `TravelModIDs` and `ModIDs` entry (dependencies included)
        through `ZeroPay_PakEngineLibrary.QueueModContentRelease`, then `ClearTravelInformation`, clears
        `TravelModIDs` and `EnteredTravelLevel`. The saved lobby selection is not touched.
      * `ReturnToLobby()` (server): `ReleaseTravelMods`, clears `ModIDs` (the session's advertised mods), then
        `ServerTravel(GetServerLobbyMapName(), absolute)` with the existing non-seamless travel.
      * `K2_OnClientMapLoaded` (graph page "Travel EventGraph", clients only): while a travel is active, loading a UGC
        level (`/Game/ZeroPayMods/...`) sets `EnteredTravelLevel`; loading a non-UGC level afterwards (the lobby after
        a match, or the main menu after a disconnect) calls `ReleaseTravelMods`. The download-and-rejoin flow
        (client goes to the main menu before it ever entered the level) keeps its travel information.
      * `HandleNetworkError` now calls `ReleaseTravelMods` instead of `ClearTravelInformation`.
    * `BP_ZP_ServerLobbyLogic`: `LaunchGame_SERVER` calls `GI.SaveLobbySelections` just before
      `ExecuteLobbyMigration`. New `RestoreSavedLobbySelections` (sets only the replicated `ServerLobbySettings` and
      `GameModeConfigOptions`; nothing is mounted, downloaded or launched) is called from `OnRep_OwningPawn`'s server
      branch, right after the existing reset: claiming the lobby (listen host: automatically; dedicated: the first
      pawn in `BP_ZP_ServerLobbyHostZone`) resets the settings to a fresh struct, so a restore at BeginPlay was wiped
      (and on a listen host it ran before the widget existed). The host can press Start straight away:
      `LaunchGame` uses the server's settings. Limitation: the host widget's editable panels (game-mode combo box,
      option list) are not rebuilt from the restored settings (existing `UpdateUIFromServerSettings` only updates the
      overview and Start button); changing anything there sends the widget's own state, as before.
    * C++ `UZeroPay_PakEngine` (mount bookkeeping, deferred release). **`UnmountPak` was a stub that returned true and
      did nothing**, so no mod was ever unmounted, and every match mounted its paks again (the engine's `Mount` does
      not reject duplicates). Now: `MountPak` keeps a set of mounted pak paths, mounts a pak once ("already mounted")
      and cancels a pending release of it. `UnmountPak` queues a release instead of unmounting (repeat requests,
      shared dependencies and the listen host's server + client paths merge into one). A 1 s core ticker releases the
      pak only when no async load is in flight and no package under the mod's roots
      (`/Game/ZeroPayMods/UGC<id>/`, the pak's mount folder) is still loaded (forcing a GC on the first attempt and
      every fifth); then `Unmount` + `UnRegisterMountPoint`. After 120 s it gives up and the pak stays mounted (a later
      match reuses it). New library functions: `QueueModContentRelease(ModID)`, `IsModPakMounted(ModID)`,
      `GetPakMountState`, `IsUGCLevel(World)`. `GI.ResetServer` (error paths) now really releases its mods too.
    * C++ `ZeroPay_MiscSupportUtils::ServerTravel`, found in the PIE tests: an absolute travel drops the URL's
      options, including `listen`. A dedicated server build listens on every map anyway, but a **listen-server host**
      (and the editor's in-process PIE server) stopped listening after the map change, so clients could never
      reconnect. This also affected the existing lobby → mod travel on listen servers. The helper now appends
      `?listen` for an absolute travel on a listen server (or a dedicated-mode world with `GIsClient`, i.e. PIE); the
      engine never forwards it to clients. Dedicated server builds are unaffected.
  * **Sequence (dedicated server):** match ends → mod calls `RequestLevelEnd` (repeats ignored) →
    `HandleLevelEndRequested` → `BeginLevelEndTransition` → `GI.ReturnToLobby` → mods queued for release, session
    mods cleared → `ServerTravel(lobby)` → clients reconnect (non-seamless), load the lobby, release their mods and
    travel state → server lobby `ServerLogic` updates the session → the host claims the lobby → previous selection
    restored → old level torn down, GC → paks unmounted when nothing uses them.
  * **PIE results 2026-12-27** (dedicated server + 2 clients, and listen server + 1 client; mods are editor content in
    PIE, so nothing is pak-mounted and the release path is a no-op there; travel info faked on the clients where the
    lobby's multicast would set it; the lobby → mod step after verification and mounting was driven from Python because
    the real launch needs mod.io and would mount the cooked pak inside the editor):
    * TDM → lobby (dedicated): one "[LevelEnd] requested" and one "transition started" line for three requests in one
      frame plus repeats a second later (repeats return false); one `ProcessServerTravel`; both clients reconnected
      ("Join succeeded"), each got a `BP_ZP_DesktopCharacter_r1` in the lobby, the server world runs
      `BP_ZP_GameMode_r1`; both clients logged "Left the match level" and cleared their travel state.
    * Lobby → TDM → lobby → TDM → lobby (dedicated, then listen): every travel reconnected all clients; selection
      saved on launch; after each return the selection (game mode, map, mod IDs, FriendlyFire option) was restored when
      the host claimed the lobby (listen: automatically; dedicated: pawn moved into the host zone) and replicated to the
      clients; restoring started nothing (no migration, download or travel log).
    * `RequestLevelEnd` + `ResetToLobby` in the same frame in TDM: one transition. In the lobby both are ignored
      ("Ignored: already in the server lobby"), no travel.
    * Pak bookkeeping (editor, dummy paks built with UnrealPak in the scratch folder): duplicate mount refused, release
      deferred, repeated release merged, re-mount cancels a pending release, release completed after 1 s when nothing
      was loaded; for a mod whose editor content stayed loaded the release waited, warned at 30 s and gave up at
      120 s leaving the pak mounted, as designed.
    * Not seen as new: "Failed to create server session" (PIE has no EOS login), `GetCurrentSessionInfo: Session not
      found`, the ABP `TryGetPawnOwner` errors, and in PIE the server game instance shows a faked travel entry
      ("EditorLocalTest") again after every map load (existing PIE-only `ZeroPayInitGameMode` behaviour).
    * A Live Coding patch of the ServerTravel change crashed the editor at the next PIE start (access violation in
      ntdll); after a normal build the same code ran without problems. Treat as a Live Coding artefact.
  * **Remaining packaged tests (TDM-5):**
    * Windows clients + Linux dedicated server: full match → scoreboard → countdown → lobby, then (a) the same mod again
      and (b) a different mod; each time check that clients reconnect and spawn, the host gets the previous selection,
      and the server log shows one level end, "[Pak] … pak mounted" once per mod per match (no "already mounted" on the
      second match unless a release was abandoned) and "[Pak] … released (unmount ok)" after the return.
    * The same on a listen-server host (Windows) with one client: host keeps listening, client reconnects.
    * Quest 3 client in the cycle (also checks the open "Lobby-to-mod travel" Quest mount issue).
    * Session browser after the return: the lobby should no longer list the previous mod. EOS session updates may not
      remove old `MID_`/`MSN_` attributes; check and record.
    * Host widget: with the restored selection, Start works without touching the panels; record how the panels look.
    * A client that downloads the mod during the lobby → mod travel (main menu, then rejoin) still joins the match.
  * **Rebuild needs:** C++ (`ZeroPay_GameMode_r1`, `ZeroPay_PakEngine`, `ZeroPay_MiscSupportUtils`) and the
    Blueprints `BP_ZP_GameMode_r1`, `BP_ZP_GameInstance_r1`, `BP_ZP_ServerLobbyLogic` → new Win64, Linux server
    (auto-deploys) and Quest packages. No mod recook for TDM-5 (TDM already calls `RequestLevelEnd`; mods that never
    call it, such as CODz, are unaffected; `BP_TDM_GameMode` and `BP_CODz_GameMode` compile).
  * **Superseded in part (2026-12-27, custom lobbies and mod lifecycle, uncommitted):** see
    `Docs/ZeroPay_CustomLobbies_ModLifecycle.md`. Mods now have explicit owners (selected lobby / gameplay); the 120 s
    release abandonment is removed (a waiting release blocks the next match with its reason instead); matches return
    to the selected lobby (`GetLobbyDestinationMap`); the host's lobby panels are rebuilt from the restored selection
    (`WBP_ServerLobbyMain.RestoreHostPanels`), which removes the panel limitation above.
* **TDM-3: bots' bullets cause no damage.** (Framework: `BP_ZP_GunBase_r1` + `BP_ZP_Bullet_Base_r1`; TDM policy)
  * Chain traced in dedicated-server PIE 2026-12-26 (graphs read per graph; live bullets traced from Python on the
    server and client worlds):
    1. Firing decision: `BP_ZP_PlayerBot_Character.AttackEnemy` → `Bot_ManualFireWeapon_SERVER(Target)` →
       `Bot_OnManualFire` → `Fire_SERVER` (server only). Worked: every bot had a target and emptied its magazine.
    2. Targets (TDM): the old `BP_TDM_Bot_AIController.IsTargetValid` accepted enemy TDM bots and enemy
       `BP_TDM_PlayerCharacter_VR` (the desktop character is a subclass of it, so desktop players were handled), and
       returned **true for every other actor**, e.g. a dead player's spectator pawn (`BP_ZP_VRSpectator_r1` is a
       `ZeroPay_VRCharacterBase_r1`, not a TDM character) of either team. (Corrects the earlier note that desktop
       players fell through.)
    3. Server bullet: `PerformHitLogic_SERVER` spawns `BulletActorClass` at `BulletFireLocation`, Owner = gun, no
       explicit instigator (the engine then copies the gun's instigator, the bot), `AdjustIfPossibleButDontSpawnIfColliding`.
       Traced bullets spawned, flew at the target and stopped on enemy bot capsules. Only ~57 spawns were rejected for
       collision in thousands of shots, so deferred item 2 is not the cause.
    4. **Failure point:** `BP_ZP_Bullet_Base_r1` `OnProjectileStop` → `ServerLogic` only waits a tick and destroys
       the bullet ("we have removed server-side collision now because we do not have rewind support yet"). Damage
       exists only on the client path: the **locally controlled** instigator calls
       `BP_ZP_VRCharacter_r1.EscaluateClientHitToServer` → `ApplyPointDamage` on the server. Bots have no client, and
       the visual bullets spawned for a bot (`VisualiseFiredBullet`) are not locally controlled, so they only play the
       impact. **No code path applied damage for a bot's shot.**
    5. Damage application (`ApplyPointDamage` → bot `ReceiveAnyDamage` / VR character `ReceivePointDamage`) works.
       There is no rewind anywhere; bot hits are server-side, so none is needed for them.
  * Fix, framework (backups: originals in `I:\GameDev\Backups\ZeroPayVR_TDMBotDamage_2026-12-26`, the intermediate
    state in `I:\GameDev\Backups\ZeroPayVR_TDMFriendlyFire_2026-12-26`):
    * `BP_ZP_GunBase_r1`: variable `SpawningServerAuthoritativeBullet` (bool), set true just before and false just
      after the `SpawnActor` in `PerformHitLogic_SERVER`.
    * `BP_ZP_Bullet_Base_r1`: variable `ServerDamageInstigator` (Controller); function
      `InitialiseServerAuthoritativeDamage`, called **first in BeginPlay** (BeginPlay runs inside the gun's `SpawnActor`,
      before the bullet can move or hit anything): on the server, if the owner gun has the flag set and the gun is
      held by a `BP_ZP_PlayerBot_Character`, it stores the bot's controller. Function
      `ApplyServerAuthoritativeDamage(HitInfo)`, called first in `OnProjectileStop` → `ServerLogic`:
      `ApplyPointDamage(HitActor, Damage, -FwdVector, HitInfo, ServerDamageInstigator, gun)` only for a marked bullet
      and never on the shooter's own pawn.
    * Why a flag and not the instigator: the engine gives the server bullet the gun's instigator, and on a listen
      server the visual bullet of the same shot is spawned in the same world, so neither "no instigator" nor "has
      authority" tells them apart. The first version (gun marks the bullet after `SpawnActor` returns) had a timing gap
      and once hit a bullet destroyed while spawning; it has been removed (`ConfigureServerBullet` deleted).
    * Framework, found once bots could kill humans: `BP_ZP_VRCharacter_r1.GetPlayerName` (death-shot display, called
      with the killer) cast the killer to `BP_ZP_PlayerController_r1` and logged "Accessed None" for every death by a
      bot. It now accepts any controller and returns an empty name when there is no ZeroPay player state.
  * Fix, TDM (friendly fire, team identification, scoring):
    * `BP_TDM_GameMode`: `GetTDMTeamIndex(Actor)` (Pawn or Controller → PlayerState → `BP_TDM_PlayerState.TeamIndex`,
      −1 without a team) and `GetTDMTeamIndexOfPlayerState`: the single team lookup for VR, desktop and bot
      characters and controllers. `CanApplyTDMDamage(DamagedActor, InstigatedBy)`: the TDM team-damage policy
      (allowed when friendly fire is on, when there is no instigator, for self damage, or when either side has no
      team; refused between team-mates when friendly fire is off).
    * Policy applied server-side in every TDM character's damage event: `BP_TDM_Bot_Character.ReceiveAnyDamage` and a
      new `ReceivePointDamage` override in `BP_TDM_PlayerCharacter_VR` (graph page "Damage"; the desktop character
      inherits it). Both use a small pure `PassesTDMDamagePolicy(InstigatedBy)`; refused damage never reaches the
      framework's health handling. The policy lives only in TDM, so other mods keep their own rules.
    * Default consistent: `EnableFriendlyFire` is false in the game mode, false in the lobby settings struct
      `STRUCT_TDM_GameModeSettings` (checked, unchanged) and now false in `BuildPIEConfigOptions` (was "true"). It stays
      a lobby option (applied by name through `ZeroPay_GameMode_UserConfigLibrary`).
    * `BP_TDM_Bot_AIController.IsTargetValid`: only combat characters (`BP_ZP_PlayerBot_Character` or
      `BP_ZP_VRCharacter_r1`) whose TDM team (same lookup) is known and differs from the bot's are targets, whatever
      the friendly-fire setting. Spectators, unpossessed (dead) bots and other actors are ignored.
    * Scoring: human deaths were never scored (no Deaths for the victim, no Kill for the killer). New
      `BP_TDM_GameMode.RecordTDMPlayerDeath(Player, Killer)`, called from `PlayerDiedEvent` before the respawn request,
      scores them like bot deaths. Team kills: `TeamKillPointsPenalty` (−100) was added to **Kills** in
      `BP_TDM_Bot_Character.GiveControllerKillPoint`; it is now taken from **Points** (no kill counted), in both places.
  * PIE results 2026-12-26 (Python monitor bound to every character's `OnTakeAnyDamage` on the server; "applied" =
    the victim's health fell; friendly fire toggled at runtime through the config-option library):
    * **Friendly fire off** (dedicated, 100 s, default settings): bot → enemy bot 248 hits applied; bot → friendly
      bot 349 hits, **all refused**; every remaining "refused" enemy hit was on an already-dead bot. Human → friendly
      bot refused, human → enemy bot applied (client hit RPC). Friendly bot → human refused (75 → 75), enemy bot →
      human applied.
    * **Friendly fire on** (dedicated): bot → friendly bot 123 applied, bot → friendly human 6 applied, human →
      friendly bot applied, friendly bot → human applied (100 → 80).
    * **Bot kills human, human respawns:** e.g. 19:58 and 20:16 "[PlayerDied] ... killer BP_TDM_Bot_AIController_C_n",
      "Respawn scheduled", "Respawning player" 5 s later; the human's Deaths +1; no GetPlayerName errors after the fix.
    * **Kill and score attribution**, checked per kill (counter deltas at the moment of the killing hit): 31 enemy
      bot kills, 18 bot team kills, 1 bot → human kill, 1 human → friendly-bot team kill, all correct: victim
      Deaths +1; enemy kill: killer Kills +1, Points +100 (`AdditionalScorePerKill`); team kill: Kills unchanged,
      Points −100. Assists +25 each. The 51 checked deaths are from the friendly-fire-on run: 31 enemy kills by
      bots, 18 bot team kills, 1 bot → human kill, 1 human → friendly-bot team kill.
    * **Scoreboard identities:** every death adds one Death, only an enemy kill adds a Kill, so
      Σ Deaths = Σ Kills + team kills (+ deaths with no killer). Kills = Deaths over a whole match therefore holds only
      without team kills: the friendly-fire-**off** runs (dedicated 96/96, listen server 84/84, Points = 100 × Kills +
      25 × Assists). In the friendly-fire-on runs Kills < Deaths is expected; those runs were checked per kill (above),
      not by totals, because the monitor started after the first kills. Not exercised in PIE: a human killing a
      human team-mate (`RecordTDMPlayerDeath` team-kill branch; the two PIE humans were on opposite teams).
    * **Targeting** (target sampled every frame): enemy bots and enemy desktop players only; no friendly target in
      any run, with friendly fire off or on. "No team" samples are targets that died while still being the bot's
      current target (dead bots are unpossessed; dead humans become spectators).
    * **Listen server, player damage applied once:** host shot with a held gun (Python-driven) at an enemy bot: two
      bullets per shot (visual, server), neither marked; exactly one damage event per shot (70 → 40 → 10 → −20 with
      30 damage), killer credited (host 2 kills, 225 points). Bot damage on the listen server also worked
      (80 enemy hits applied, 52 friendly refused). One shot showed the existing client-authoritative behaviour (deferred item 9): the
      visual bullet hit a wall while the server bullet hit the bot, so no damage; not a double-damage case.
    * Dependent Blueprints compile: `BP_ZP_Gun_KA47_r1`, the UGC6106253 (WaW) bullet subclasses, `BP_TDM_Bot_Character`.
  * Security note (not new, not changed): the player path trusts the client's hit claim (hit actor and damage come from
    the client RPC). Release-relevant; belongs with the rewind work.
* **TDM-4: check that bots simulate reloading correctly.** (Framework: `BP_ZP_GunBase_r1`, `BP_ZP_PlayerBot_Character`)
  * Defect confirmed in PIE: within about 70 s every bot had 0/30 ammo, kept its target and never fired again.
  * Root cause: the reload is driven by `OnEmpty_SERVER` (bound by `BP_ZP_PlayerBot_Character` →
    `HandleGunEmptyEvent_SERVER`: stop firing, delay 0.5 s to 1.2/0.9/0.6 s by difficulty, `FillMagazine_SERVER`,
    fire again). `OnEmpty_SERVER` is raised only when `UseBullet_SERVER` fails, i.e. on a shot attempted with an empty
    magazine (for players: the chambered round). For bots `CanOwnerFireGun` refuses to fire at 0 bullets, so that shot
    never happens and the reload never starts. The repeating server fire timer kept running.
  * Fix: `BP_ZP_GunBase_r1` pure function `HasChargeForNextShot(ChargedAfterShot)` replaces the condition of the
    "charged after the shot?" branch in `PerformHitLogic_SERVER`: for a bot owner it returns false when the magazine
    is now empty, so the shot that empties the magazine raises `OnEmpty_SERVER`. Players: unchanged.
    `BP_ZP_PlayerBot_Character`: pure function `CanResumeFiringAfterReload` (alive, gun and magazine valid) checked
    after the reload delay, so a bot that died during the delay neither refills nor restarts its dropped gun.
  * PIE results: reload delays 0.46–1.39 s after the magazine emptied (frame sampling included), refilled to 30
    (`MaxBullets`), firing resumed; up to 9 complete cycles per bot in one run (92 reloads in 75 s), 38 in the final
    100 s run; magazines never went below 0. **Death mid-reload** (a bot killed by script the frame its magazine hit 0,
    in four runs): its dropped gun stayed at 0 ammo with no target and no owner, never refilled or fired again, no
    errors. Respawned bots get a new pawn and a new, full gun.

**Packaged validation (user, 2026-12-27):** the TDM-2/3/4 changes (commits `7505dd2`, `2366447`, `ed3dba0`) were
validated on the Windows client against the Linux dedicated server. The first attempt failed only because the live
server was still the 17 Dec build (the staged build had not been deployed; the old server also crashed on the new mod's
unresolved `OnPlayerDied` reference). Since then `LinuxServerCookInConsole.bat` deploys automatically after a
successful build. **Quest 3 verification remains outstanding** (the Quest items below).

**Remaining packaged-test requirements (TDM-1 to TDM-4):**
* VR (Quest 3 and PCVR): late join in phase 2 and after match end (TDM-1); death and respawn, including a death by a
  bot (TDM-2); being hit by bots, friendly and enemy, with friendly fire off and on (lobby option) (TDM-3).
* Real held-gun firing by VR players on a dedicated Linux server: enemy hits damage, team-mate hits refused with
  friendly fire off, one damage per hit; the same once on a listen-server host if listen servers are used.
* Bots on the packaged Linux server: damage, reload cycles and death mid-reload (as in PIE), and the scoreboard
  (Kills, Deaths, Points) after a full match.
* Two humans on the same team with friendly fire on: a team kill gives the killer −100 Points and no Kill, the victim
  +1 Death (not exercised in PIE).
* Desktop clients on the packaged build: the same as the PIE desktop runs, as a regression check.
* Rebuild order: the framework changes (C++ `ZeroPay_GameMode_r1`; Blueprints `BP_ZP_GunBase_r1`,
  `BP_ZP_Bullet_Base_r1`, `BP_ZP_PlayerBot_Character`, `BP_ZP_VRCharacter_r1`) need new Win64, Linux server and Quest
  packages; the TDM assets (`BP_TDM_GameMode`, `BP_TDM_Bot_Character`, `BP_TDM_Bot_AIController`,
  `BP_TDM_PlayerCharacter_VR`, `BP_TDM_PlayerController`) need a UE 5.9 mod recook and upload of UGC5199871 after the
  new base game is deployed (the mod calls the new framework functions). Other mods: no recook needed for these
  changes (the framework additions are additive), but run the pending DebugMod / Der Riese / GunRange regression tests
  on the new packages. TDM-5 (end-level transition): built 2026-12-27, see its own rebuild and test notes.

Related framework issues that also show up in TDM, kept under their own entries and not ranked here: a departed
player's pawn stays in the world (deferred item 6 above), and a connected Quest client does not mount the mod when the
server travels from the lobby ("Lobby-to-mod travel" section below).

**Quest 3 validation outstanding (status 2026-12-29).** The Quest 3 headset is temporarily unavailable. Still to run on
Quest 3: the TDM-1 to TDM-5 items above, the DebugMod / Der Riese / GunRange regression tests for the 1x MSAA workaround,
the "Lobby-to-mod travel" mount check, and the custom-lobby packaged tests (`Docs/ZeroPay_CustomLobbies_ModLifecycle.md`
§9 and §11, including direct hosting). One open issue is to be revisited by the user when the headset is back.
Windows and Linux server packages of 2026-12-29 (from `b81d24a`) were tested by the user before committing.

**Deferred observations, Windows packaged tests of 2026-12-29 (not investigated).** Seen while two Windows game
instances ran on the same machine (host + client). The cause is not established; two instances on one machine are not
yet a trusted multiplayer test setup, but that is not assumed to be the cause either. Revisit with separate physical
devices if needed:
* PAK unmount failures on the client: `[Pak] /Game/ZeroPayMods/UGC…/ released (unmount FAILED) after 1.0 s` for the
  lobby (UGC6631700) and gameplay paks (UGC6005574, UGC6055676, UGC6106253) when they were released.
* Client connection timeouts: `UNetConnection::Tick: Connection TIMED OUT`, `NetworkFailure: ConnectionTimeout`.

**Outstanding mod-specific work: UGC6005574 broken texture reference (2026-12-29).** `MI_CODz_Takeo`
(`/Game/ZeroPayMods/UGC6005574/Blueprints/GameLogic/Character/Meshes/Takeo/`) references
`/Game/ZeroPayMods/UGC6631700/Data/textures/camo_base_gloss`, which does not exist (load error in the editor log). The
texture's original was the last asset of the obsolete `/Game/CODz` folder, removed in Git on 2026-12-29; a copy of it is
kept outside the repository in `I:\GameDev\Backups\ZeroPayVR_CODz_camo_base_gloss_2026-12-29`. UGC6005574 is a local,
untracked mod; fix the reference in the mod itself (not changed by this work) before its next cook and upload.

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

## Quest colour fade and UGC mod cook corrections (2026-12-17) – pending manual testing

* **Quest red/pink tint after every level fade-in** – fixed in `BP_ZP_PlayerController_r1` / `BP_ZP_VRCharacter_r1`
  (leftover BeginPlay `SetHMDColor` test removed; Android `SetHMDColor` uses compositor colour scale only and restores
  (1,1,1,1) at `FadeAmount 0`; damage feedback cannot override level-transition fades; cancelled damage restores the
  colours). Details: `UnrealEngine_Customisations.md` §2b. Not a UE 5.9 regression (the test call dates from
  2026-10-11).
* **UGC mod cook produced empty mods in UE 5.9** – fixed in the ZeroPay mod pipeline (process-only never-cook override,
  empty-mod-pak guard). Details: `UnrealEngine_Customisations.md` §2a, `UE5.9_Migration_ProjectRules.md` §4.
* **Quest 3 lightmap flicker while moving (UE 5.9 regression)** – fixed by engine shader patch E59-2 (2026-12-18), validated
  on Quest 3 by the user on 2026-12-18 with `r.MeshDrawCommands.UseCachedCommands=1` and no measurable performance cost.
  Details: `UnrealEngine_Customisations.md` §2a. Still to do: Windows and Linux server packages with E59-2 (the shader
  output there is unchanged), and recooking UGC mods with the patched engine (user).
* **Outstanding (user):** Quest 3 runtime (no tint after fade-in; damage flash appears and clears, also when killed
  mid-flash; travel and respawn fades), Windows desktop/PCVR fades and damage flash, Linux server deployment and joins,
  CigarRoom planes (E59-1) on all clients, UGC recooks with the corrected pipeline and the UGC regression matrix.
* Known limitation kept deliberately: if a fade-down arrives during the 1.25 s Quest fade-in delay, the pending delay
  still runs the fade-in afterwards (pre-existing behaviour of `TriggerVRHeadsetFade_OWNER`, not changed).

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

## Quest 3 GPU hang (investigation CLOSED 2026-12-21; workaround validated for TDM, defect UNRESOLVED)

**Status: Quest 3 GPU hang mitigated using a device-specific 1x MSAA workaround. Underlying rendering defect
unresolved. Re-evaluate on future Unreal Engine or Quest driver upgrades.**

Do not describe the hang as fixed. The cause inside the Adreno driver or Unreal's render pass is not known.

**Reproduction.** Quest 3 (Adreno 740, Vulkan 1.3.295, driver 0x80345009), UE 5.9.0, Vulkan, Mobile HDR, mobile
multiview, 4x MSAA (also 2x). The mobile `SceneColorRendering` render pass (three subpasses: base, translucency and
depth read, inline tonemap resolve) hangs the GPU when both multisampled subpasses (0 and 1) issue no draw. One populated
multisampled subpass is enough to stay healthy. Naturally this happens in the first scene passes after a map load,
which contain only the tonemap draw.

**Signature.** Kernel log `adreno-gen7-gmu … GPU hang detected` and `kgsl-3d0 … status 00F305A7` (once `00F795A7`),
three or four times about 375 ms apart, then `gpu fault threshold exceeded`, an `xrWaitFrame` failure, and either a
frozen process or `VK_ERROR_DEVICE_LOST`.

**Record of the tests (evidence: `I:\GameDev\E59-3_rev3_runs\`).**

| Run | Date | Setup | Result |
|---|---|---|---|
| Earlier sessions | 2026-12-17 to 12-19 | Travel into TDM/FAKE (UGC 5199871), DebugMod (UGC 6607338), base-game GunRange, 4x | Hang after travel. Der Riese (UGC 6055676) loaded without it. |
| R1 | 12-20 | DebugMod travel, 4x, journal revision 3 | Hang. The failing scene pass held one draw (tonemap); base pass empty. |
| R3 | 12-20 | DebugMod, started at 1x, then switched live to 4x | 1x healthy; 4x hung at once on an empty scene pass. |
| R4 | 12-20 | DebugMod travel and play at 1x only | **No hang. Level displayed correctly (user-confirmed).** |
| R5 | 12-21 | Main menu, 4x, draw isolation mask 7 (base, translucency and fog draws suppressed) | **Hang reproduced at the main menu**: no travel, UGC or multiplayer needed. Suppressing only one of the two subpasses stays healthy. |
| V1 | 12-21 | Validation layer, original pass | Pass is invalid Vulkan (VUID 06872, 06853, resolve hazard). |
| R6 / V2 | 12-21 | Same as R5 with E59-4 (conformant pass) | Validation clean, **hang unchanged**. |
| R7 | 12-21 | Mask 7 without depth resolve, XR depth layer or occlusion pass | Hang unchanged. |
| R8 | 12-21 | Normal rendering, no isolation, travel into TDM | 2x: hang on the first post-load frames. **1x: no hang, level playable (user-confirmed).** Live 1x/4x switching at the menu: no hang. |

Ruled out as required conditions: the tonemap draw, occlusion queries, the depth resolve, the XR depth layer, the
colour LUT dispatch, travel itself, UGC content, multiplayer, and the invalid mixed-sample subpass (E59-4).
Not tested: the E59-5 variants (colour initial layout, Qualcomm shader resolve, load operations, non-transient
attachments, guard draws, separate tonemap pass). No public report of this exact hang was found
(`scratchpad_evidence_2026-12-21\adreno_research\report.md`).

**Validation of the workaround (2026-12-21, evidence `I:\GameDev\E59-3_rev3_runs\F1_final_verification_1x\`).**
Production-intended Quest package (APK SHA-256 `9c0f888f…0e7be8`, build-id `1026d3c3…`, no E59-3, no launch override,
no validation layer, no isolation). Log: `Selected Device Profile: [Meta_Quest_3]`, `Pushing Device Profile CVar:
[[r.MSAACount:4 -> 1]]`, console query `r.MSAACount = "1"  LastSetBy: DeviceProfile`.

| Map | Result |
|---|---|
| Original, fully populated TDM (`LVL_GM_TDM_TestHarness1`, UGC 5199871, recooked and re-uploaded by the user) | **Passed** (user-confirmed; log 17:30–17:33: new pak downloaded and mounted, map loaded on a dedicated server, player spawned, no kernel GPU hang line, no Vulkan, device-lost or OpenXR error). |
| Cut-down TDM (`LVL_FAKE_Persistent`) | Loaded twice at 17:11–17:12 with the same package, no hang. |
| DebugMod (UGC 6607338) | **Pending regression test** on this package (passed at 1x on 2026-12-20 with the diagnostic build, R4). |
| Der Riese (UGC 6055676) | **Pending regression test.** |
| GunRange (base game) | **Pending regression test.** |

The investigation is closed. No further rendering investigation or engine change unless the user asks for it.

**Open items carried forward for engine or Quest driver upgrades.**

1. The underlying defect (multisampled scene pass with both multisampled subpasses empty) is unresolved; follow the
   upgrade checklist below before removing the workaround.
2. DebugMod, Der Riese and GunRange are untested on the final package.
3. Quest 3S, Quest Pro and Quest 2 keep 4x MSAA and are untested for this hang.
4. E59-4 must be reviewed on every upgrade (`UnrealEngine_Customisations.md` §2a).
5. The stencil-write synchronisation hazard and `VUID-vkCmdDraw-None-09600` (sections below) stay open.
6. The untested E59-5 hypotheses are listed above in case the work is ever reopened.

**Workaround (project configuration only, 2026-12-21).** `Config/DefaultDeviceProfiles.ini`:

```
[Meta_Quest_3 DeviceProfile]
+CVars=r.MSAACount=1
```

* The engine's Android device profile selector picks `Meta_Quest_3` when `DeviceMake == "Oculus"` and
  `HMDSystemName == "Meta Quest 3"` (log: `Selected Device Profile: [Meta_Quest_3]`). Parents: `Android_OpenXR` →
  `Android_Mid` → `Android`. `Meta_Quest_3S`, `Meta_Quest_Pro`, `Oculus_Quest2` and `Oculus_Quest` are sibling
  profiles, so they keep 4x. **They have not been tested for this hang.**
* `DefaultEngine.ini` still has `r.MSAACount=4` and `r.Mobile.AntiAliasing=3`. Windows and PCVR (including a Quest 3
  used through Link, Air Link or Virtual Desktop) never select an Android profile and are unchanged.
* The device profile is applied during engine start, before the RHI and any render target exist, with priority
  `SetByDeviceProfile`. That is above project settings, scalability groups and `GameUserSettings`, so graphics-quality
  changes cannot raise it. Only a console command, a command-line or `[ConsoleVariables]` override, or C++/Blueprint
  code that sets the variable can. On 2026-12-21 no project C++, Blueprint, map, config file or packaging script set
  `r.MSAACount` (source and asset search). **Never add one for Quest.**
* Visual cost: no multisample edge smoothing on Quest 3. Accepted by the user on 2026-12-21.

**Upgrade checklist (new Unreal Engine version or new Quest system software/driver). Do not restore MSAA
automatically; this is a manual test the user decides to run.**

1. Build and install a normal Development Quest package with the workaround still in place. Confirm
   `r.MSAACount = "1"` (`LastSetBy: DeviceProfile`) and that the game plays.
2. Start capturing the kernel log: `adb logcat -b kernel -b main` filtered for `GPU hang`, `kgsl` and `adreno`.
3. Temporarily restore 4x for one launch only, without editing any file:
   `adb shell setprop debug.ue.commandline "-ini:Engine:[ConsoleVariables]:r.MSAACount=4"`, then start the game.
   Confirm with the console command `r.MSAACount` (expect 4) and the log line `Set CVar [[r.MSAACount:4]]`.
4. Travel into each original failing map: TDM/FAKE (`LVL_FAKE_Persistent`, UGC 5199871), DebugMod (UGC 6607338),
   GunRange, plus Der Riese as the control. Repeat each several times; the hang appeared within the first second
   after the load.
5. Any `GPU hang detected` line or freeze means the defect is still present: keep the workaround.
6. Clear the override in every case: `adb shell setprop debug.ue.commandline ''`.
7. Only if every map passes repeatedly, and the user approves, remove the `Meta_Quest_3` entry, repackage and repeat
   the whole test on the packaged default before calling the workaround removed.
8. Also check whether Epic changed the mobile custom resolve subpass (`FVulkanRenderPassBuilder::BuildCreateInfo`,
   `MobileShadingRenderer.cpp`) and review E59-4 (`UnrealEngine_Customisations.md` §2a).

**Engine state after the investigation.** E59-3 (diagnostic journal) removed, E59-5 cancelled, E59-4 kept as a
correctness correction. The two validation findings below stay open as separate items.

## Lobby-to-mod travel: connected Quest client does not mount the mod (recorded 2026-12-21, NOT investigated)

Seen once during the final Quest verification (log `F1_final_verification_1x\ZeroPayVR_travelfail.log`); unrelated to
rendering. Not investigated beyond the client log; no Blueprint or C++ was read.

* The client joined while the dedicated server was in `LVL_Server_Lobby_Office`. The server entry advertised no mod ID
  and the client mounted no mod pak. When the server travelled to `LVL_GM_TDM_TestHarness1`, the client reported
  `TravelFailure: PackageMissing` and returned to the main menu. The mod was downloaded and valid at that time.
* The immediate rejoin mounted the pak correctly but failed with `Session (ZeroPayVRSession) already exists, can't join
  twice` (shown as "UnknownError"): the EOS session of the first join was not destroyed after the travel failure.
* Works: restart the game and join when the server is already on the mod map.

## Vulkan mobile scene pass: stencil-write synchronisation hazard (recorded 2026-12-21, NOT corrected)

Outstanding, deliberately kept out of engine customisation E59-4 (user decision 2026-12-21) so the first E59-4 device
test has one variable. The E59-4 result is now established (pass conformant, hang not cured) and the hang investigation
is closed; this item stays open on its own. Any correction is a new engine modification and needs explicit approval.

**Validation message (complete; revision 3 APK without E59-4, Quest 3, main menu, 4x MSAA, `-vulkanvalidation=2
-vulkandebugsync`; evidence `I:\GameDev\E59-3_rev3_runs\V1_validation_layer\validation_messages.txt`, copy in
`I:\GameDev\Backups\UE59_EngineCustomisations\E59-4_ConformantCustomResolvePass\evidence_original_build\`):**

```
[2026.12.21-09.14.20:409][  0]LogVulkanRHI: Warning: *** [Error:Validation(SYNC-HAZARD-WRITE-AFTER-WRITE)] vkCmdDrawIndexed(): WRITE_AFTER_WRITE hazard detected. vkCmdDrawIndexed writes to stencil aspect of depth-stencil attachment  in subpass 1 (VkImageView 0x12bb00000012bb, VkImage 0x111b000000111b[SceneDepthZ:(FVulkanTexture*)0x0x6f1f5c02a0]), which was previously written during an image layout transition initiated by vkCmdNextSubpass.
The current synchronization allows VK_ACCESS_2_INPUT_ATTACHMENT_READ_BIT accesses at VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, but to prevent this hazard, it must allow VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT accesses at VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT.
```

* **Affected resource:** the multisampled scene depth/stencil image (`SceneDepthZ`), stencil aspect, in the mobile
  scene render pass.
* **Accesses:** earlier write = the automatic layout transition at the first `vkCmdNextSubpass` (subpass 0
  depth/stencil layout → `DEPTH_READ_ONLY_STENCIL_ATTACHMENT_OPTIMAL`); later write = a subpass 1 draw's stencil write
  in the fragment-test stages.
* **Dependency responsible:** subpass 0→1 in `FVulkanRenderPassBuilder::BuildCreateInfo`
  (`Engine/Source/Runtime/VulkanRHI/Private/VulkanRenderpass.h`, "Color write and depth read sub-pass"). Its
  destination scope is `FRAGMENT_SHADER` / `INPUT_ATTACHMENT_READ` only (with E59-4, in the mixed-sample custom
  resolve pass, plus `COLOR_ATTACHMENT_OUTPUT` / `COLOR_ATTACHMENT_READ`), so subpass 1's depth/stencil attachment
  accesses are not ordered after the transition.
* **Scope:** pre-existing engine behaviour, identical in UE 5.5; it applies to the plain depth-read pass as well as the
  custom resolve pass. E59-4 neither fixes nor worsens it. After E59-4 the message's "current synchronization allows"
  clause is expected to also list `COLOR_ATTACHMENT_READ` at `COLOR_ATTACHMENT_OUTPUT`; that is not a new violation.
* **Proposed correction (not applied):** widen the 0→1 dependency destination with
  `VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT` and `VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT`, the two bits the
  message names. Probably incomplete: the layer names only the first failing access, so stencil writes or depth tests
  performed in early fragment tests would also need `VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT` and
  `VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT`. Decide the scope (custom resolve pass only, or every depth-read pass)
  and confirm with a validation run before and after.
* **Related, also not addressed:** subpass 0 colour writes versus subpass 1 colour writes are not expressed by the 0→1
  dependency either (not reported; the layer prints one message per identifier and may be hiding it);
  `VUID-vkCmdDraw-None-09600` (scene colour input-attachment descriptor layout) and `VUID-vkCmdDrawIndexed-None-07839`
  (dynamic stencil reference never set) from the same run.
* **Observed effect:** none attributed. Whether it contributes to the Quest GPU hang is unknown.

## Vulkan mobile scene pass: `VUID-vkCmdDraw-None-09600` input-attachment layout (recorded 2026-12-21, UNRESOLVED)

Unresolved investigation item (user decision 2026-12-21), kept alongside the stencil-write hazard above. **Do not
assume the `SceneDepthZ` instance is pre-existing or newly introduced by E59-4** until comparable unfiltered evidence
exists from both builds. No correction proposed yet.

The identifier is reported by both builds, but the first (and only printed) instance names a different image:

Original build (revision 3 APK, `I:\GameDev\E59-3_rev3_runs\V1_validation_layer\`):

```
[2026.12.21-09.14.21:108][  0]LogVulkanRHI: Warning: *** [Error:Validation(VUID-vkCmdDraw-None-09600)] vkQueueSubmit(): pSubmits[0] command buffer VkCommandBuffer 0x69df0ff320[FVulkanCommandBuffer 19] expects VkImage 0x11180000001118[SceneColorMS:(FVulkanTexture*)0x0x6f1f5bfa80] (subresource: aspectMask = VK_IMAGE_ASPECT_COLOR_BIT, mipLevel = 0, arrayLayer = 0) to be in layout VK_IMAGE_LAYOUT_GENERAL--instead, current layout is VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL.
```

E59-4 build (`I:\GameDev\E59-3_rev3_runs\V2_validation_layer_E59-4\`):

```
[2026.12.21-10.22.53:597][  0]LogVulkanRHI: Warning: *** [Error:Validation(VUID-vkCmdDraw-None-09600)] vkQueueSubmit(): pSubmits[0] command buffer VkCommandBuffer 0x69dbd0ded0[FVulkanCommandBuffer 19] expects VkImage 0x10c600000010c6[SceneDepthZ:(FVulkanTexture*)0x0x6f1c1b4d20] (subresource: aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT, mipLevel = 0, arrayLayer = 0) to be in layout VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL--instead, current layout is VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL.
```

Both end with the same spec sentence: "…all image subresources identified by that descriptor must be in the image
layout identified when the descriptor was written."

* **What is known:** both are input-attachment descriptor layout checks reported at `vkQueueSubmit`; in both the
  "current" layout equals the attachment's layout after the render pass. The engine writes input-attachment descriptors
  with `GENERAL` unless `r.Vulkan.InputAttachmentShaderRead` is set, while the custom resolve subpass declares scene
  colour as `SHADER_READ_ONLY_OPTIMAL` (`VulkanRenderpass.h`).
* **What is not known:** whether both instances occur in both builds (the engine prints one message per identifier,
  `r.Vulkan.UniqueValidationMessages=1`, and the layer stops after 10 repeats), whether the check is a true violation
  or an artefact of when the layer evaluates the layout, and whether E59-4 changed anything here.
* **Evidence needed:** one validation launch of EACH build with the one-per-identifier filter off from process start,
  same scene, then compare the full set of 09600 instances. Not scheduled (no further validation launches for now).
