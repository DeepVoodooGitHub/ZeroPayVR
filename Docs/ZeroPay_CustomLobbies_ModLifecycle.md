# ZeroPayVR – Custom UGC lobbies and mod lifecycle

Status 2026-12-27: implemented and tested in the editor (PIE and simulated fixtures). Committed locally
(fd25225, 6a8bd05, 4cd3d74, 7218c2e) and focused-review corrections (§10) committed separately after them; not pushed. **Not packaged.**
No production lobby mod exists yet. Packaged tests are listed in section 9.
Update 2026-12-28: generic travel information and mod initialisation for every lobby (§10.5), committed locally;
packaged testing is pending.
Update 2026-12-29: direct hosting of a custom lobby (§11), committed locally (b81d24a). Packaged testing on Windows
(Win64 + Linux server packages built from b81d24a) is in progress by the user; Quest 3 validation is outstanding (§11, "Testing
status"). The test lobby mod UGC6631700 is local only and ignored by Git (`.gitignore`); it is never committed.

Terms used in this document and in the code:

| Term | Meaning |
|---|---|
| **Selected lobby mod** | The UGC mod (category `Lobby`) chosen as the server's lobby. `0` = the standard ZeroPay lobby. |
| **Lobby dependencies** | The full (transitive) `UGCDependancies` tree of the selected lobby mod. |
| **Gameplay mods** | The mods the host launches a match with (game mode, map, workshop assets). |
| **Gameplay dependencies** | The full (transitive) dependency tree of the gameplay mods. |

## 1. Architecture

```
 server config "LobbyModID"  ─┐                         ┌─ ServerLogic.ExecuteLobbyMigration (verify → download → mount
 hosted session lobby choice ─┴─► GI.SelectedLobbyModID │   → dependencies → AttemptServerTravelEvent)
                                         │              │
 standard lobby loads → InitialiseZeroPayVR ─► HandleServerLevelInitialised ─► (once) ExecuteLobbyMigration(lobby)
                                                                                   │
                     CommitServerTravelContent ◄──────────────────────────────────┘
                       ├─ lobby:    validate definition, claim SelectedLobby role, pin versions, ActiveLobbyMap
                       └─ gameplay: claim Gameplay role, pin versions
                                         │
                      GameState.SessionModContent (replicated) ─► clients: check versions, mount, claim, release rest
                                         │
                     PublishServerTravel (server travel information) ─► GameState.SessionTravel (replicated)
                                         │                               ─► clients: SetTravelInformation, or cleared
                                    OnServerTravel (presentation only: transit messages, fades)
                                         │
                           ServerTravel ─► new world: GameMode init ─► RunWorldInitObjects (InitUGCObjects)
```

* **C++ library `UZeroPay_ModLifecycleLibrary`** (`Plugins/ZeroPayMod/Source/ZeroPayMod/ModSupport/ZeroPay_ModLifecycle.h/.cpp`)
  is the single place for lobby selection, content ownership, transitions and lobby-aware level checks. Blueprints
  call it; it does not depend on any lobby Blueprint.
* **Mount ownership (`UZeroPay_PakEngine`)**: every mounted mod has a record with a set of *owners*
  (`<GameInstance>#<id>|Lobby` or `|Gameplay`) and the pinned version. A pak is unmounted only when it has no owner and
  nothing uses its content. One process-wide record per mod, so a listen host (server + client in one process) and
  PIE (several game instances) mount once and release once.
* **Transitions** reuse the existing `BP_ZP_ServerLogic` flow, with five integration points:
  1. `ExecuteLobbyMigration` start → `BeginContentTransition`: refuses while released content is still unmounting or
     the selected lobby is still being prepared; the reason is shown on the transit panel, nothing is started.
  2. `UpdateUI` error status → `AbortContentTransition`: a failed download/verification stops the transition for good.
  3. `AttemptServerTravelEvent` start → `GetUnresolvedDependencies`: dependencies of dependencies are found, verified,
     downloaded and mounted through the existing dependency path until none is missing.
  4. Before `OnServerTravel` → `CommitServerTravelContent`: claims and pins, or stops the transition with the reason
     (refused file updates, invalid lobby definition); `GI.ResetServer` then releases and returns to the lobby.
  5. `GI.ResetServer` / `ReturnToLobby` / `ReleaseTravelMods` → `ReleaseServerTravelContent` / `GetLobbyDestinationMap`
     / `ReleaseGameplayContent`.
  6. After a successful commit, before `OnServerTravel` → `PublishServerTravel` (2026-12-28, §10.5): the server's
     travel information and the replicated `SessionTravel`.
* **Clients** follow `AZeroPay_GameState_r1::SessionModContent` (replicated, includes pinned versions and the lobby
  flag) and `SessionTravel` (rejoin session and destination mods) instead of the standard lobby actor, so a custom
  lobby with its own Blueprints works the same way. Mounting, travel information and the download-and-rejoin route
  are framework functions; the lobby's `OnServerTravel` / `UpdateUIEvent` handlers are presentation only.

## 2. Selecting the lobby

* **Dedicated server:** key `"LobbyModID"` in the server configuration JSON (`ServerSample.json`, or the file given
  with `-config=`), as a number or `"UGC<id>"`. Missing or `0` = standard lobby. Read once in `GI.Init`.
  A future rotation can switch configuration files between server runs; no scheduler exists (deliberately).
* **Listen host:** the lobby choice in the main menu "Start game" panel (`WBP_MM_StartGame`, created at run time by
  `CreateHostedLobbyChoice`: standard lobby plus every installed mod tagged `Lobby`; hidden when there are none).
  The choice rebuilds its list when `BPO_ModioEngine.Client_ModListChange` fires (after subscriptions, update
  validation and unsubscribes) and the installed lobby mods differ, so a lobby mod subscribed in the Workshop
  appears without a restart (2026-12-29; it polls every 3 s only if that event cannot be found).
* **Listen host, direct (2026-12-29):** "Host Game" calls `HostSelectedLobby`; it never opens the standard lobby
  first. See §11 for the full sequence, failure handling and review. With the standard lobby selected it returns
  false and the panel opens the Office lobby as before.
* **Activation (dedicated server):** the server always starts in the standard lobby. `InitialiseZeroPayVR` →
  `HandleServerLevelInitialised` calls `ExecuteLobbyMigration` once for the selection (1 s later). On success the
  server travels to the lobby mod's `persistentlevel`, which becomes the session's lobby.
  `BPO_ModioEngine.GetModWithMap` accepts a Lobby-only mod as the level to travel to only during this activation
  (`IsLobbyActivationInProgress`); matches still need FullMod or Level. Until 2026-12-29 it refused Lobby
  entirely, so every activation failed with "No choosen mod has any actual level to launch".
* **Failure (dedicated server):** any error (download, verification, missing/invalid definition, not tagged `Lobby`, no level, refused
  update) logs `[Lobby] The selected lobby mod UGC<id> could not be used: <reason> The standard ZeroPay lobby is used
  instead…`, marks the lobby `Failed` and leaves (or returns) the server in the standard lobby. It is not retried
  until the server restarts or a new hosted session starts: no retry, no travel loop. A preparation that never reports
  back is abandoned after 120 s (`BeginContentTransition`).
* A different lobby cannot be selected while one is active or being prepared; it needs a restart (dedicated) or a new
  hosted session (listen).

## 3. Lifetimes

| Content | Mounted | Owner role | Released |
|---|---|---|---|
| Selected lobby mod + lobby dependencies | when the lobby is activated | `SelectedLobby` | server restart / hosted session ends / activation fails |
| Gameplay mods + gameplay dependencies | per match, before the travel | `Gameplay` | return to the lobby (match end, error, reset) |
| Shared by both | once | both | when the last owner releases it |

* Clients mount and claim what `SessionModContent` lists and release roles that are no longer listed, so lobby changes
  and returns are followed without the standard lobby actor. Leaving the session (any standalone map, e.g. the main
  menu after a disconnect) releases everything (`HandleSessionLeft`); a non-seamless travel reconnect does not.
* **No force unmount.** Release waits until no async load is in flight and no package of the mod is loaded. It warns
  after 30 s and every 60 s after that, and never gives up (the earlier 120 s abandonment is removed). While a release
  is waiting, a new match is refused with the mod's name and the number of packages still loaded.
* Saved lobby selections (game mode, map, options) are kept apart from mounts: restoring them after a match downloads,
  mounts and launches nothing.

## 4. Versioning and update restrictions

* **Release tag:** the ZeroPay upload pipeline (`UploadPakModFile`) now gives every platform file of one release the
  same mod.io `version`: `zp-r1:<UTC yyyy.mm.dd-HHMMSS>`. A new tag starts when a platform is uploaded again under the
  current tag, or after 4 h. Per-platform files keep their own ids and dates; the tag is what makes Windows, Android
  and Linux files of one release comparable.
* **State:** `Saved/Mods/<id>/state.json` gains `file_version` (the tag of the installed file) and `category_flags`
  (mod.io tags as `EUGCTagCategory` bits). Older installs without a tag are accepted but cannot be compared.
* **Pinning:** the version is pinned at the first claim. The files of a mounted mod are never replaced
  (`CanReplaceModFiles` guards `UnzipFileAsync`, `UpdateModStateFile` and the server's `AddModToDownload`).
* **Selected lobby tree:** never updated while selected. Since the focused review (§10) a newer version on mod.io
  **does not block matches**: the server logs "UGC<id> stays at the selected lobby's version '…' for this match;
  mod.io has a newer version … If the match content needs the newer version, restart the server" and the match uses
  the pinned (mounted) version. A match is refused, with the mod named, only when content it needs cannot be
  obtained, or a mod owned by the current match would need its files replaced. Nothing is substituted silently and
  conflicting versions are never mounted.
* **Version identity:** see §10.2. Two versions count as the same only when both carry `zp-r1` tags that match,
  or (untagged legacy uploads) both have the same mod.io file id for the same platform. Anything else is
  "unverified": used as it is, with one explicit warning per content set.
* **Gameplay mods:** released on return; the next match's verification installs the newer version (developer
  workflow: play → return → upload → next match uses the new version, no restart).
* **Clients:** a gameplay mismatch during a match, or a different version of the lobby the session already runs,
  disconnects the client with `OutdatedClient` and a message naming the mod and both versions. While the server is
  moving from a lobby to new content (published transition), missing or different destination content, including a
  lobby being entered, sends the client to the main menu with the server's travel information (the existing
  download-and-rejoin flow). Rules: `DecideContentRoute`, §10.5.

## 5. Contract for custom lobby mods (UGC authors)

A lobby mod is a full mod tagged **Lobby** on mod.io (`EUGCTagCategory::Lobby`). It is cooked, packaged, validated
and uploaded exactly like a Full Mod, for every platform. Minimum contract:

1. `ZeroPayDefinition` with the `Lobby` category flag and `persistentlevel` set to the lobby level.
2. The level Blueprint calls **`InitialiseZeroPayVR`** on the server, as every ZeroPay level does (session
   advertisement, `BP_ZP_ServerLogic`, lobby content advertisement).
3. Any game mode derived from `ZeroPay_GameMode_r1` / `BP_ZP_GameMode_r1` (own rules, pawns, UI allowed).
4. **Starting a match:** get `BP_ZP_ServerLogic` (spawned by `InitialiseZeroPayVR`) and call
  `ExecuteLobbyMigration(LobbySettings, ConfigOptions)`. That is all the networking needed: the framework verifies,
  downloads and mounts the content, records and replicates the travel information, mounts it on clients, sends
  clients with missing or different mods to the main menu to download and rejoin, and travels. Optional, for
  presentation only: bind `UpdateUIEvent` (progress, errors) and `OnServerTravel` (the server is about to travel;
  e.g. a transit message or fade, multicast to clients by the lobby). Do not mount paks, call `SetTravelInformation`
  or open the main menu in these handlers. Optional: `GI.SaveLobbySelections` before it, to get the selection back
  after the match.
5. **Receiving returning players:** nothing is needed. Matches return to the selected lobby (`GetLobbyDestinationMap`)
   with the existing full map change; clients reconnect and get the lobby content from `SessionModContent`.
   `RequestLevelEnd` is ignored inside any session lobby.
6. Must not depend on the standard lobby's Blueprints or visuals (`BP_ZP_ServerLobbyLogic`, `WBP_ServerLobbyMain`).
7. Updating a lobby mod needs a server restart (or a new hosted session) to take effect.
8. **InitUGCObject:** optional. When the lobby mod's (or a dependency's) definition names one, it runs on the server
   (and listen host) at game mode initialisation of every lobby world, including each return from a match. Lobby
   mods are not initialised inside a match, although they stay mounted. Anything clients need must replicate
   (e.g. `GameState.RegisterGuns`).

## 6. mod.io configuration (to do on mod.io; not changed by this work)

* Add the tag option **`Lobby`** to the game's existing category tag group (the group holding `Full-Mod`,
  `Game-Mode`, `Level`, …). The game reads tags by the enum display name, case-insensitive.
  **Done 2026-12-27** (verified read-only: group `FullMod`, checkboxes, `Lobby` listed; `tags=Lobby` queries are
  accepted, 0 mods tagged so far). Note: `FullModCustomGM` has the display name
  "Full-Mod (supports GM override)", which is not a mod.io tag option, so a mod with that flag would send an
  unknown tag on submission (pre-existing, unrelated to Lobby).
* Lobby mods must be uploaded through the ZeroPay pipeline so the files carry the shared `zp-r1:` version.
* The workshop toolbar now offers a "Lobby" type filter (added at run time to `cbox_TypeFilter`).

## 7. Changed files

C++ (`Plugins/ZeroPayMod/Source/ZeroPayMod/` unless noted): `ModSupport/ZeroPay_ModLifecycle.h/.cpp` (new),
`Pak/ZeroPay_PakEngine.h/.cpp`, `ModSupport/ZeroPay_ModEngine.h`, `ModSupport/ZeroPay_ModEngine_Management.cpp`,
`ModSupport/ZeroPay_ModEngine_Download.cpp`, `ModSupport/ZeroPay_HTTPEngine.h/.cpp`,
`ModSupport/ModUpload/ZeroPay_ModUploadFunctionLib.cpp`, `Support/ZeroPay_UGCSupportUtils.h`,
`Support/ZeroPay_MiscSupportUtils.cpp`, `VR/ZeroPay_GameInstance_r1.h/.cpp`, `VR/ZeroPay_GameState_r1.h/.cpp`,
`VR/GameMode/ZeroPay_GameMode_r1.h/.cpp`, `Plugins/ZeroPayModCore/.../ZeroPayMod_DefinitionDataAsset.h`
(`EUGCTagCategory::Lobby = 13`, appended; existing values unchanged).

Blueprints (backups: `I:\GameDev\Backups\ZeroPayVR_CustomLobby_2026-12-27\Content\`):

| Asset | Change |
|---|---|
| `BPO_ModioEngine` | `AddModToDownload`: `RequestModFileReplacement` guard |
| `BP_ZP_ServerLogic` | `ExecuteLobbyMigration` guard, transitive dependencies + commit in `AttemptServerTravelEvent`, `UpdateUI` error → abort |
| `BP_ZP_GameInstance_r1` | `ResetServer` (ownership release, lobby destination), `ReleaseTravelMods`, `ReturnToLobby`, `K2_OnClientMapLoaded` (`IsMatchLevel`) |
| `WBP_MM_StartGame` | Construct → `CreateHostedLobbyChoice`; Host Game → `HostSelectedLobby`, Office lobby only when it returns false (2026-12-29) |
| `BPO_ModioEngine` (2026-12-29) | `GetModWithMap`: the Lobby category counts as a level only while `IsLobbyActivationInProgress` |
| `WBP_ServerLobbyMain` | `RestoreHostPanels` (new), call from `UpdateUIFromServerSettings`; restored option values in `PopulateModConfigSettings`; no sync while restoring; `bHostEditedPanels` |
| `WBP_WorkshopToolbar` | Construct → "Lobby" type filter option |

Also fixed on the way (affects lobby discovery): a failed mod.io lookup no longer wipes an installed mod's
`state.json` name, options and tags (`UpdateModStateFileViaModInfo`).

## 8. Editor test results (2026-12-27)

Fixtures: temporary dummy paks and `state.json` files (`Saved/Mods/999999101` lobby, `…102` lobby dependency,
`…103` gameplay; `6005574` dummy pak only), all removed afterwards. Real mods are editor content in PIE, so the
mount path was driven with fixtures; the real lobby → mod launch (mod.io + cooked paks) was not run in PIE.

| Test | Mode | Result |
|---|---|---|
| Lobby/gameplay ownership, shared dependency kept when gameplay released, gameplay-only pak unmounted | listen PIE | pass |
| File replacement refused for lobby-owned, gameplay-owned and shared mods (messages name the mod and version); allowed after release (pak unmounted first) | listen PIE | pass |
| Commit refused after refused updates ("The match was not started…"); next `BeginContentTransition` clears it | listen PIE | pass |
| `GetUnresolvedDependencies` with real definitions (one level; filtering of known mods) | editor | pass; deeper trees by code review only (no content has them) |
| Lobby activation failure (fake lobby, mod.io 404): Failed, standard lobby kept, clear log, no retry | listen PIE + server travel | pass |
| Selection rules (refused while active/preparing; allowed after failure) | listen PIE | pass |
| Hosted lobby choice lists installed lobby mods and sets the selection; hidden without lobby mods | standalone PIE (main menu) | pass (control is unstyled) |
| Host panels rebuilt from the restored selection (game mode, option values incl. listen-host ordering); nothing sent; no rebuild once the host has edited | listen PIE + server travel | pass |
| `SessionModContent` replication: 2 clients claim, server release propagates, paks unmounted once | dedicated PIE, 2 clients | pass |
| Pending release (package still loaded) refuses the next match with the reason, warns at 30 s, never abandoned | dedicated PIE | pass |
| TDM-5 regression: lobby → TDM → `RequestLevelEnd` (one accepted) → lobby, clients reconnect and release; `RequestLevelEnd` ignored in the lobby | dedicated PIE, 2 clients | pass |

Not testable in one editor process: client/server version mismatches (shared `Saved/Mods`), a real lobby mod's
activation and travel, platform files, Quest.

## 9. Outstanding work and packaged tests

* Packaged (Windows client + Linux dedicated, then Quest 3): server with `"LobbyModID"` of a test lobby mod
  (needs a lobby mod uploaded with the new pipeline and the mod.io `Lobby` tag) → lobby active, clients join, match,
  return to the custom lobby, late joiner, lobby update refused with message until restart.
* Developer workflow: play → return → upload new gameplay version → next match uses it without restart; check
  `[Pak] … released (unmount ok)` before the next match and no "already mounted".
* Version mismatch: client with an older lobby / gameplay version → disconnected with the message.
* Listen host (Windows), direct hosting of a custom lobby: see the packaged test list in §11.
* Packaged startup with a lobby mod whose mod.io lookup fails: lobby still listed (state kept).
* Deferred, not implemented: fetching an older pinned file by `file_id` for clients (mismatches are reported
  instead); lobby rotation scheduler; styled hosted-lobby control in the designer; configurable lobby-specific
  settings (decision 2026-12-27: deferred; when added they must be a separate lobby settings set, not the gameplay
  `ModSettingsStruct`; a Lobby-only mod without a settings struct is the supported form for now).
* Fixed in the focused review (§10): Linux paks requested by Windows listen hosts; "latest file" selection;
  `HasUGCTagCategoryFlag` / `SetUGCTagCategoryFlag` bit handling; server downloads dropping `category_flags`.
* Pre-existing, recorded only: `UpdateModStateFileViaModInfo` stores the current time as `date_updated`; the
  installed-mod filter (`Full-Mod` vs `FullMod`) and the missing mod.io tag for "Full-Mod (supports GM override)"
  are separate technical debt (`Docs/UE5.9_Migration_TechnicalDebt.md`, deferred items 11 and 12); the editor asserts on exit (`FoundElement == PlatformFileToRemove`, `PlatformFileManager.cpp`) after paks were
  mounted in the session (seen since 2026-10-29, shutdown only, saved assets unaffected).

## 10. Focused review (2026-12-27, separate commits on top of fd25225..7218c2e)

### 10.1 Platform-specific pak selection

* Cause: `BPO_ModioEngine` server graph hard-coded `ModIOPlatform_LinuxServer` in both `GetModioFilesAsync` calls
  (`BeginDownloadAssetEvent`, `BeginVerifyModEvent`), so a Windows listen host downloaded Linux paks.
* Fix: both calls now take `ZeroPay_ModEngine.GetPlatform()` (Linux dedicated → LinuxServer/linux, Windows host →
  windows, Quest → android). Clients already used their own platform. Linux dedicated server behaviour is unchanged.

### 10.2 Version handling

* **mod.io probe (read-only, 4 real mods, game 10012):** platform filtering is enabled for the game. With the
  `X-Modio-Platform` header, `GET /mods/{id}/files` returns only the live file for that platform (`result_total` 1,
  equal to `platforms[].modfile_live`) whatever the sort; without it the list is oldest-first by id (the API's
  default sort is `id` ascending), so `_limit=1` alone could pick the **oldest** file.
* **Fix (`UZeroPayModAsync_GetModioFile`):** requests `_sort=-id&_limit=20` and takes the first file whose
  `platforms[]` lists the requested platform with status 1 (approved); otherwise fails with "mod.io has no file
  approved for <platform> for this mod". Correct with and without platform filtering.
* **Identity (`CompareModVersions`):** both `zp-r1` → compare tags; only one tagged → different; same platform and
  both file ids known → compare file ids; otherwise **unverified**. `SessionModContent` now also carries the
  server's file id and platform. Unverified mods are used as they are, with one warning (log + screen) naming them:
  "Mod versions could not be verified against the server (uploaded without release versions) … update these mods
  or ask the author to publish them again." Verified differences keep the existing disconnect / main-menu handling.
* **Legacy state:** older `state.json` files have `file_id` 0, and their `date_updated` is the local install time,
  not mod.io's (checked: UGC5199871 state 1798404927 vs mod.io file 1798325346). The installed file can therefore not
  be identified, and no file id is back-filled (a first attempt to back-fill on matching dates was removed: the
  dates never match). Such installs are "unverified" until reinstalled; every new download records its file id.
  All live files today are untagged legacy uploads, so cross-platform comparisons (Windows client vs Linux server)
  stay unverified until mods are republished through the `zp-r1` pipeline.
* **Lobby dependencies without tags:** treated like any other mod: pinned at first claim, never replaced while
  selected, unverified against clients unless the file id matches on the same platform.
* **Newer lobby version:** no longer blocks matches (see §4). A newly required gameplay dependency that cannot be
  downloaded, or a conflict with a mod owned by the match, refuses the match with an explicit message.

### 10.3 Categories and dependency testing

* `ModCategoryFlags` (definition) and `state.json` `category_flags` both store `1 << EUGCTagCategory`
  (Lobby = 13 → 8192). Lobby discovery and filtering use `HasTagCategory`, which was already correct.
* Fixed: `HasUGCTagCategoryFlag` / `SetUGCTagCategoryFlag` used the enum value as the mask (no callers, so no
  serialized data affected); the setter now takes the flags by reference. Server-side `WriteModStateFile` dropped
  `category_flags`, so a lobby mod updated by a server lost Lobby discovery; it now keeps them.
* Fixed (editor plugin): `EUW_ZP_ModioWindow` `ValidateMod` had unconnected `ModCategoryFlags` pins on its two
  `HasTagCategory` nodes, so Game-Mode-only mods with settings were rejected.
* Multi-level fixture tree (temporary `ZeroPayDefinition` assets UGC99920001–6, removed): lobby L→S; gameplay
  G→A; A→B,S; B→C; S→C; C→S (cycle). Progressive resolution [A], [B,S], [C], []; from scratch [A,B,S,C]; lobby only
  [S,C]; lobby then match [S,A,C,B] (shared S/C not re-downloaded); zero/negative ids ignored; cycle terminates.
  All pass. Category tests (8192/Lobby, 16/Weapons, tag-name round trip) pass.
* PIE (dedicated + 2 clients): lobby-pinned mod with newer version → match committed with the pinned version;
  match-owned mod needing replacement → match refused, next attempt succeeds; `SessionModContent` with file id and
  platform replicated; unverified warning shown once per client.

### 10.3a Lobby category in the editor mod tools (after the mod.io tag was added)

* mod.io (read-only): `Lobby` is in the `FullMod` checkbox group; `tags=Lobby` queries are accepted (0 mods yet).
* Creation: `CreateMod` → `CreateAndSaveModDefinitionFile` writes flags 0; the author ticks categories in the
  `ModCategoryFlags` bitmask (`BitmaskEnum = EUGCTagCategory`), where Lobby is bit 13 (8192).
* Validation (`EUW_ZP_ModioWindow.ValidateMod`, run on the live window with a temporary definition copied from
  UGC5199871, removed afterwards): Lobby only, no settings struct → **pass** (Full-Mod not required); Lobby only
  with a `ModSettingsStruct` → refused ("only supported in Game-Modes, Full-mods…"; lobby settings are deferred
  and must later be separate from gameplay settings, §9); Full-Mod + Lobby with settings → pass. The same function gates upload.
* Tags for submission: `Upload EventGraph` feeds `SubmitModChanges.InTags` from
  `BuildModCategoryArrayFromFlags(Definition.ModCategoryFlags)`: 8192 → `["Lobby"]`, 8193 → `["Full-Mod", "Lobby"]`.
  Mod creation itself (`AddModWithLogo`) sends no tags; they are set by this edit call.
* Filtering: the workshop type filter returns the combo label (`GetTypeFieldString`), sent as `tags=Lobby` to
  mod.io (`QueryFilteredMods`); installed-mod tags map back to 8192 (`BuildModCategoryFlagsFromTagNames`).

### 10.3b PIE regression after the ServerLogic rewiring (dedicated + 2 clients, Office lobby)

* `ExecuteLobbyMigration` (TDM 5199871): `BeginContentTransition` → mod.io verify ("valid and up-to-date") → pak
  mounted → `AttemptServerTravelEvent` → `AddUnresolvedDependencies` → **All Resolved** → "Attempting to find level"
  → hard-reference validation passed. The editor then asserted while loading the mod's Blueprints from the cooked
  pak (`StructScriptLoader.cpp`, `BytecodeIndex == BytecodeBufferSize`): mounting a real cooked pak over the same
  mod's editor content is not supported in PIE (known limitation, §8). Travel and commit need the packaged test.
* Missing dependency (temporary in-memory dependency `UGC99920099` on the TDM definition, reverted, not saved):
  dependency found, verify → download → mod.io 404 "The requested mod id could not be found" → failure reported;
  server stayed in the lobby; the next `BeginContentTransition` succeeded. The direct dependency was handled by the
  existing main-mods step, so the transitive "Missing" branch of the new node was verified by wiring and by the
  fixture tests of `GetUnresolvedDependencies`, not by a live run.
* Empty travel list: All Resolved → "Could not find any valid workshop items that contained a level", reset to lobby.

### 10.3c Failed-transition cleanup (after the review commits)

* Found in 10.3b: after the failed transition the TDM pak stayed mounted with no owner (`owners=[]`), because the
  error path (`AbortContentTransition`) only stopped the transition and the pak was not yet claimed.
* Rule: `BeginContentTransition` records the mods mounted at that moment (`ContentTransitionMountBaseline` on the
  game instance). When the transition fails, every pak mounted **since** then that **nobody owns** is released
  (`ZeroPayLifecycle::ReleaseTransitionLeftovers`). Mods mounted before the transition (the selected lobby, its
  dependencies, anything else) and every owned mod are left alone. The release goes through `UnmountPak`, which
  waits until no package of the mod is loaded, so nothing in use is force-unmounted.
* Failure points that release: `AbortContentTransition` (download/verify error), `ReleaseServerTravelContent`
  (ResetServer), `CommitServerTravelContent` refusals (pending refusals, lobby validation, match claim failure; a
  refused match claim also drops the gameplay claims it had just made, `ReleaseOwner` with the earlier set kept).
  A pak mounted by a late download callback after the abort is released by the next `BeginContentTransition`.
  A committed transition clears the baseline, so a stale abort afterwards releases nothing. A lobby activation still
  in progress is never touched by a refused match request.
* PIE test with temporary fixture paks (UnrealPak, ids 99920051–55 under `Saved/Mods`, removed afterwards;
  dedicated server + 2 clients, Office lobby; no real cooked pak migration):
  | Case | Result |
  |---|---|
  | Lobby L + dependency S claimed as SelectedLobby; transition mounts S again + new N; abort | N released; L, S kept with their lobby owners |
  | Mount N; commit [N, unmounted id] (claim fails) | refused; N's gameplay claim dropped, N released; L, S kept |
  | Mount N; ResetServer path (`ReleaseServerTravelContent`) | N released; lobby kept |
  | Abort, then a late mount N2; next `BeginContentTransition` | N2 released at the next begin; begin succeeded |
  | Successful commit [M, S]; stale abort afterwards | nothing released; M gameplay-owned, S lobby + gameplay |
  | Match end (`ReleaseGameplayContent`) | M released (clients' claims too, via `SessionModContent`); S kept by the lobby |
  | Lobby released, session content refreshed | 0 paks mounted, 0 releases pending |
* Version identity: automation test `ZeroPay.ModLifecycle.VersionIdentity`
  (`Private/ZeroPay_ModLifecycleTests.cpp`, temporary `state.json` for id 99920070, removed by the test) passed:
  **different `zp-r1` tags → Different (mismatch), also with the same file id and on another platform**; same tag on
  another platform → Same; tagged vs untagged (either side) → Different; untagged same file/same platform → Same;
  untagged other file → Different; untagged other platform or unknown local file id → Unverified. Different leads to
  the existing disconnect / main-menu handling on the client.

### 10.4 Blueprint changes in the review

| Asset | Graph | Change |
|---|---|---|
| `BPO_ModioEngine` | Server EventGraph | `GetPlatform` into both `GetModioFilesAsync` calls |
| `BPO_ModioEngine` | `AddModToDownload` | re-laid out, comment box "Never replace the files of a mounted mod" |
| `BP_ZP_ServerLogic` | EventGraph, `AttemptServerTravelEvent` | five-node dependency chain replaced by one `AddUnresolvedDependencies` node (Missing / All Resolved); Missing routed by reroute knots through the gap above the section |
| `BP_ZP_ServerLogic` | EventGraph, `ExecuteLobbyMigration`; commit section; `UpdateUI` | inserts placed inline, failure paths below, no backward wires (layout only) |
| `BP_ZP_GameInstance_r1` | Server EventGraph `ResetServer`, `ReleaseTravelMods`, Travel EventGraph | layout only |
| `WBP_ServerLobbyMain` | `RestoreHostPanels`, `SyncSettingsWithClients`, Session Overview | layout + comment boxes (layout only) |
| `WBP_MM_StartGame` | EventGraph Construct | layout + note |
| `EUW_ZP_ModioWindow` | `ValidateMod` | category pins connected (behaviour fix) |

Backups of the pre-review assets: `I:\GameDev\Backups\ZeroPayVR_CustomLobby_Review_2026-12-27\`. Blueprint
readability standards: `Docs/ZeroPay_BlueprintReadability.md`.

### 10.5 Generic travel information and mod initialisation (2026-12-28)

**Server travel information.** `UZeroPay_ModLifecycleLibrary::PublishServerTravel(TravelModIDs)` is called by
`BP_ZP_ServerLogic.AttemptServerTravelEvent` after `CommitServerTravelContent` succeeded and before
`OnServerTravel`. It calls the game instance's `SetTravelInformation(GetCurrentSessionID_AsString, mods)` (the server
copy that the standard lobby's `TravelEvent_SERVER` used to write) and publishes the same to
`AZeroPay_GameState_r1::SessionTravel` (`FZeroPaySessionTravel`: sequence, active, session id, mod ids and names),
replicated with `SessionModContent` in the same update. Every lobby gets it; nothing is copied into lobby Blueprints.

**Client travel information.** `OnRep_SessionTravel` → `GI.HandleSessionTravel` (clients only; listen host and server
skip) calls `SetTravelInformation` once per sequence. Both properties arrive in the same bunch and `SessionModContent`
is handled first, but its main-menu route only fires 1.5 s later and then stores the published transition again right
before `OpenLevel`, so the main menu always sees the current session and mods. Without a published transition the
route clears the travel information instead (no stale rejoin).

**Stale transitions.** `BeginContentTransition` (a new transition), `AbortContentTransition` (download/verify error) and
`ReleaseServerTravelContent` (`ResetServer`) withdraw a published transition (`CancelSessionTravel`, sequence
increments, inactive) and clear the server's travel information. Clients then clear theirs and cancel a pending
main-menu route. A new world has a new `GameState` with nothing published, so the match does not re-apply the lobby's
transition; the client keeps its travel information into the match (as before, used by `K2_OnClientMapLoaded` /
`ReleaseTravelMods`).

**Client routing (`DecideContentRoute`).** No problem → nothing. In a lobby with a published transition: missing or
different content → main menu, download and rejoin; except a different version of the lobby the session already runs
→ disconnect (the server keeps that version until it restarts, so a download would loop), unless the transition
enters that lobby. Without a published transition: as before (lobby problem or any problem in a match → disconnect;
gameplay problem in the lobby → main menu). "Not installed" lobby content during a lobby activation now routes instead
of disconnecting.

**Standard lobby.** `BP_ZP_ServerLobbyLogic` `Travel EventGraph`: `TravelEvent_SERVER` keeps only the multicast;
`TravelEvent_MULTICAST` keeps the transit messages ("Attempting to mount mods (N in total)", then "Mods loaded,
waiting on server..." or "Some mods are missing or out of date: going to the main menu to download them, then
rejoining..."); `ArePaksAvailable` only chooses the message. Removed: both `SetTravelInformation` calls,
`MountPakFiles` (the framework mounts through `HandleSessionModContent`, so there is no second mount) and
`OpenLevel` (one main-menu route, from the framework). `OnServerTravel`, `UpdateUIEvent` and all public Blueprint
interfaces are unchanged.

**InitUGCObject lifetime.** An InitUGCObject is an actor spawned in the new world at game mode initialisation
(`ZeroPayInitGameMode` → `GI.ExecuteMountedUGCInitObjectsEvent`, server and listen host only, before `BeginPlay`), and
dies with that world. It registers content with the world (WaW: `RegisterGun` into the replicated
`GameState.RegisterGuns`), so server-side initialisation is sufficient for clients; client initialisation is not
added (the WaW comment "executed on both" predates commit 9e1aa29, which moved it to game mode initialisation).
`ExecuteMountedUGCInitObjectsEvent` now calls `RunWorldInitObjects` first:
* match level (`IsMatchLevel`) → the game instance's `Gameplay`-owned mods (main mods and their dependencies, shared
  ones included);
* the active custom lobby world (`ActiveLobbyMap`) → `ActiveLobbyModIDs` (lobby mod and dependencies), on activation
  and on every return from a match;
* standard lobby, main menu, anything else → nothing. Lobby-only mods are never initialised in a match.
* Only mods whose definition names an `InitUGCObject` are spawned (no more null spawns and errors for mods without
  one); `InitMod` receives the world's full content list; once per world (`InitialisedWorld`); failures are logged
  with the mod id and message.
* In the editor, when the lifecycle knows no content for the world (PIE started directly in a level), it returns
  false and the existing travel-information path (and its PIE test data) runs unchanged.

**Tests (editor; no cooked-pak travel in PIE).**
| Test | Mode | Result |
|---|---|---|
| Automation `ZeroPay.ModLifecycle.TravelInformation`: GI Blueprint travel information set/replaced/cleared through `SetTravelInformation` / `ClearTravelInformation`, names kept, duplicates merged | editor | pass |
| Automation `ZeroPay.ModLifecycle.WorldInitContent`: match = gameplay content incl. shared dependency, lobby = lobby content, other = none; InitUGCObject filter (6106253 yes, 5199871 no, unknown no) | editor | pass |
| Automation `ZeroPay.ModLifecycle.ContentRoute`: all installed, missing/different in lobby with and without published transition, running lobby version differs, entering a lobby, inside a match | editor | pass |
| Automation `ZeroPay.ModLifecycle.VersionIdentity` (regression) | editor | pass |
| All installed: commit + publish [M, S] (fixture paks) → both clients receive sequence 1 and store [M, S] before anything else, claim both, no route | dedicated PIE, 2 clients | pass |
| Failed transition after publish (`ReleaseServerTravelContent`) → withdrawn (sequence 2), clients clear their travel information, all paks released | dedicated PIE, 2 clients | pass |
| Missing mod (a not-installed entry added to the server's `SessionModContent` after publish; repeated after the `DecideContentRoute` refactor) → "The server is moving to content you do not have…", 1.5 s later the published transition is stored again ("Travel information received") and both clients open the main menu | dedicated PIE, 2 clients | pass |
| Listen host: publish → host travel information replaced (server path), one client receives it, host not handled as a client; withdraw clears both | listen PIE, 2 players | pass |
| Match world (TDM test level) with fixtures: gameplay [I (InitUGCObject), S shared], lobby [L (InitUGCObject), S] → "Initialising match content: 2 mod(s), 1 with an InitUGCObject: UGC…083", I initialised, L not; second call "already ran" | dedicated PIE | pass |
| PIE started in a match level without lifecycle content → existing editor path runs (WaW guns registered as before) | dedicated PIE | pass |
Fixture paks `Saved/Mods/99920081–84` and temporary definitions `/Game/ZeroPayMods/UGC99920083/84` (saved for the
test, deleted afterwards; 0 paks mounted at the end). Not testable in one editor process: version mismatches between
client and server (shared `Saved/Mods`; covered by `ContentRoute` and `VersionIdentity`), the real download-and-rejoin
(main menu actions are disabled in PIE), a real custom-lobby world's initialisation (covered by `WorldInitContent`),
real session ids (PIE has no EOS session: published with an empty id). PIE note: the editor's own test data in
`ExecuteMountedUGCInitObjectsEvent` (`IN_EDITOR_SESSION_ID`) still overwrites the travel information when a PIE world
with a game mode loads (the main menu included); editor only.

Blueprint changes (backups `I:\GameDev\Backups\ZeroPayVR_TravelFramework_2026-12-28\`):
| Asset | Graph | Change |
|---|---|---|
| `BP_ZP_ServerLogic` | EventGraph, `AttemptServerTravelEvent` | `PublishServerTravel` between the success `UpdateUI` and `OnServerTravel`; the rest of the success line moved right to keep it inline |
| `BP_ZP_ServerLobbyLogic` | `Travel EventGraph` | server `SetTravelInformation` removed; multicast: `SetTravelInformation`, `MountPakFiles`, `OpenLevel` removed, messages kept, new message on the missing-mods branch, comments updated |
| `BP_ZP_GameInstance_r1` | `Client/Server EventGraph`, `ExecuteMountedUGCInitObjectsEvent` | `RunWorldInitObjects` + branch before the existing path (false → existing path), section moved right, comment updated |

## 11. Direct hosting of a custom lobby (2026-12-29)

First packaged listen-host test (Windows): the host opened the Office lobby, `ExecuteLobbyMigration` verified and
mounted UGC6631700, then `GetModWithMap` refused it ("No choosen mod has any actual level to launch") because it
only accepted FullMod and Level. The lobby fell back to the Office lobby. The user asked for hosting to go straight to
the custom lobby and, on any failure, to end in the main menu with the reason in the in-game log.

**Sequence (`UZeroPay_ModLifecycleLibrary::HostSelectedLobby`, main menu, standalone):**
1. Standard lobby selected → returns false; `WBP_MM_StartGame` opens the Office lobby with `?listen` (unchanged).
2. A new hosted session starts clean: the game instance's travel information is cleared (`ClearTravelInformation`)
   and so is `GI.ModIDs` (the session's advertised mod list), lobby state `Activating`.
3. The lobby must be an installed lobby mod (`IsLobbyMod`). It and its whole dependency tree are mounted from the
   installed copies: `GetUnresolvedDependencies` (the same resolver the server transitions use) is repeated after
   each mount until nothing is missing. Nothing is downloaded: a missing dependency is a failure.
4. `ActivateSelectedLobby`, shared with the lobby migration's `CommitServerTravelContent`: definition checks (Lobby
   category, persistent level), `SelectedLobby` claims (pinning the installed versions), lobby `Active`,
   `SessionLobbyModID`, `ActiveLobbyModIDs`, `ActiveLobbyMap`, version log. The level package must exist.
5. Installed names go to `GI.LobbyModNames`; `GI.PendingHostedLobbyMap` is set and the level opens with `?listen`.

**What then runs as before (no duplicated lifecycle logic):** the lobby level calls `InitialiseZeroPayVR` (author
contract §5 item 2) → `AdvertiseLobbyContent` puts the lobby and its dependencies in `GI.ModIDs` → `BP_ZP_ServerLogic`
creates the EOS session with them (`MID_n` / `MSN_n`), exactly as the Office lobby does after `?listen`.
`HandleServerLevelInitialised` does nothing (the lobby is already `Active`). `GameState` publishes
`SessionModContent` from the `SelectedLobby` claims. Remote clients follow the existing join path: the server
browser's mod list makes them download missing mods before joining (the same path as joining any session with mods),
then `SessionModContent` makes them compare versions, mount and claim the lobby content, or go to the main menu with
the reason when their version differs. Matches start with `ExecuteLobbyMigration` from the lobby and return to
`GetLobbyDestinationMap` = the custom lobby; `ReturnToLobby` releases the gameplay claims and clears `GI.ModIDs`, the
`SelectedLobby` claims keep the lobby and its dependencies mounted, and `AdvertiseLobbyContent` re-advertises them.
Leaving the session (main menu) releases everything (`HandleSessionLeft`).

**Failures (all end in the main menu, hosting can be retried at once):**
* Before the level opens (not a lobby mod, a file or dependency not installed, invalid definition, claim refused,
  level missing): nothing is opened. The `SelectedLobby` claims are released, paks mounted by this attempt are
  unmounted when unused, `GI.ModIDs` is cleared again, the lobby state returns to `Standard` (selection kept),
  `GI.LastLobbyError` holds the reason, and `[Lobby] The selected lobby mod UGC<id> could not be hosted: <reason>…`
  goes to the in-game log (`PrintInternalString`, error) and `LogZeroPay`. No online session exists yet.
* The level does not open (`GEngine.OnTravelFailure`, or another map loads instead) or opens without a listen server
  (listening failed): `GI.FailPendingHostedLobby` logs the same kind of message and opens the main menu (or, if
  already there, calls `HandleSessionLeft`). No `BP_ZP_ServerLogic` ran as a listen server, so no session was created.
* The in-game log keeps messages printed while no log window exists (`InternalStoredLogEntries`, up to 256) and
  replays them when the main menu's log registers, so the reason is visible after the return.

**Lobby choice refresh:** bound to `Client_ModListChange` (see §2). There is no C++ mod-installation event; the
Blueprint dispatcher is found by name on the game instance's `BPO_ModioEngine`.

**Lobby-only mods as match maps:** `GetModWithMap` accepts the Lobby category only while
`IsLobbyActivationInProgress` (server preparing its selected lobby). The match picker lists only GameMode and
FullMod mods in any case; a Lobby-only mod added as a workshop asset is never taken as the match level.

**Dedicated servers:** unchanged (start in the standard lobby, `ExecuteLobbyMigration`, fall back to the standard
lobby on failure); they benefit from the `GetModWithMap` fix.

**Known limits:** the direct host uses its installed lobby version without asking mod.io for an update (the
Workshop's validation updates installed mods); clients with another version are told so and sent to the main menu,
as with any version mismatch. A custom lobby level that never calls `InitialiseZeroPayVR` leaves the host in a lobby
without an online session (the game mode's warning appears; `RequestLevelEnd` is ignored in lobbies) — an author
contract violation, not detected by `HostSelectedLobby`.

**Blueprints (backups `I:\GameDev\Backups\ZeroPayVR_DirectHostLobby_2026-12-29\`):**
| Asset | Graph | Change |
|---|---|---|
| `WBP_MM_StartGame` | EventGraph | Host Game: `HostSelectedLobby` → Branch, False → existing Office `OpenLevel`; comment box |
| `BPO_ModioEngine` | `GetModWithMap` | third category check: `Lobby` AND `IsLobbyActivationInProgress(self)`, ORed with FullMod/Level; node note |

**Status:** editor and Linux server targets build; both Blueprints compile and were checked visually. Not run in PIE
(a real cooked lobby pak cannot be used there).

**Testing status (2026-12-29, packaged):**
* Win64, Linux server and Quest 3 Development packages were built by the user from b81d24a. The Windows listen-host log
  shows test 2 working with the local test lobby UGC6631700: `[Lobby] Hosting the selected lobby mod UGC6631700 directly`
  followed by `… is active …`, with no Office lobby step. The user accepted the Windows results for committing.
* Deferred, not investigated (two Windows instances on one machine; cause not established): `[Pak] … released
  (unmount FAILED) after 1.0 s` on the client and client connection timeouts. Recorded in
  `Docs/UE5.9_Migration_TechnicalDebt.md` ("Deferred observations"); revisit with separate devices if needed.
* Quest 3 testing is deferred until the headset is available again.
* **Quest 3: outstanding.** One open issue will be revisited when the headset is available again. All the tests below
  still need a Quest 3 run (Quest host and Quest client against a Windows host / Linux dedicated server).
* UGC6631700 is a local test mod only: ignored by Git, never committed (a backup of 2026-12-29 is in
  `I:\GameDev\Backups\ZeroPayVR_UGC6631700_PreUntrack_2026-12-29`). A lobby mod for others to test must be uploaded
  through the mod pipeline with the mod.io `Lobby` tag.

**Packaged tests (to do, Windows listen host + Windows client; then Quest):**
1. Subscribe to a lobby mod with the Start Game panel open: it appears in the lobby choice without a restart;
   unsubscribe: it disappears (falls back to the standard lobby if it was selected).
2. Host with the custom lobby selected: straight into its level (no Office lobby), `[Lobby] Hosting the selected
   lobby mod … directly` and `… is active …; pinned to …` in the log, session visible in the server browser with the
   lobby's mods.
3. A client without the lobby installed joins: downloads it, joins, mounts and claims it; a client with it joins
   directly.
4. Start a match from the custom lobby and finish it: host and clients return to the custom lobby, gameplay paks
   released (`[Pak] … released`), lobby paks stay; a late joiner gets the lobby content.
5. Failure: select a lobby mod whose dependency is uninstalled (or remove its pak): stay in the main menu with the
   message in the in-game log; then host the standard lobby, and the custom lobby again after reinstalling, without
   restarting.
6. Leave the custom lobby to the main menu and host again (same lobby, then the standard lobby).
7. Dedicated server with `"LobbyModID"` of the lobby mod: migration now succeeds (regression of the old failure).

