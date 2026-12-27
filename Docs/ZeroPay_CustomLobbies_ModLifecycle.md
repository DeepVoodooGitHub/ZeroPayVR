# ZeroPayVR – Custom UGC lobbies and mod lifecycle

Status 2026-12-27: implemented and tested in the editor (PIE and simulated fixtures). **Not committed, not packaged.**
No production lobby mod exists yet. Packaged tests are listed in section 9.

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
* **Clients** follow `AZeroPay_GameState_r1::SessionModContent` (replicated, includes pinned versions and the lobby
  flag) instead of the standard lobby actor, so a custom lobby with its own Blueprints works the same way.

## 2. Selecting the lobby

* **Dedicated server:** key `"LobbyModID"` in the server configuration JSON (`ServerSample.json`, or the file given
  with `-config=`), as a number or `"UGC<id>"`. Missing or `0` = standard lobby. Read once in `GI.Init`.
  A future rotation can switch configuration files between server runs; no scheduler exists (deliberately).
* **Listen host:** the lobby choice in the main menu "Start game" panel (`WBP_MM_StartGame`, created at run time by
  `CreateHostedLobbyChoice`: standard lobby plus every installed mod tagged `Lobby`; hidden when there are none).
  It is applied when the hosted session's standard lobby starts.
* **Activation:** the server always starts in the standard lobby. `InitialiseZeroPayVR` →
  `HandleServerLevelInitialised` calls `ExecuteLobbyMigration` once for the selection (1 s later). On success the
  server travels to the lobby mod's `persistentlevel`, which becomes the session's lobby.
* **Failure:** any error (download, verification, missing/invalid definition, not tagged `Lobby`, no level, refused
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
* **Selected lobby tree:** never updated while selected. A newer version on mod.io is reported
  ("A newer version of UGC<id> is available on mod.io but is not used: … part of the selected lobby … stays at that
  version … after the server restarts (or a new hosted session is started)") and the **match is refused** with the
  dependency named. Nothing is substituted silently and conflicting versions are never mounted.
* **Gameplay mods:** released on return; the next match's verification installs the newer version (developer
  workflow: play → return → upload → next match uses the new version, no restart).
* **Clients:** a lobby-content mismatch, or a gameplay mismatch during a match, disconnects the client with
  `OutdatedClient` and a message naming the mod and both versions. Missing or outdated gameplay content while in the
  lobby sends the client to the main menu (the existing download-and-rejoin flow).

## 5. Contract for custom lobby mods (UGC authors)

A lobby mod is a full mod tagged **Lobby** on mod.io (`EUGCTagCategory::Lobby`). It is cooked, packaged, validated
and uploaded exactly like a Full Mod, for every platform. Minimum contract:

1. `ZeroPayDefinition` with the `Lobby` category flag and `persistentlevel` set to the lobby level.
2. The level Blueprint calls **`InitialiseZeroPayVR`** on the server, as every ZeroPay level does (session
   advertisement, `BP_ZP_ServerLogic`, lobby content advertisement).
3. Any game mode derived from `ZeroPay_GameMode_r1` / `BP_ZP_GameMode_r1` (own rules, pawns, UI allowed).
4. **Starting a match:** get `BP_ZP_ServerLogic` (spawned by `InitialiseZeroPayVR`), bind `OnServerTravel` (travel
  information for clients) and `UpdateUIEvent` (progress, errors), then call
  `ExecuteLobbyMigration(LobbySettings, ConfigOptions)`. Optional: `GI.SaveLobbySelections` before it, to get the
  selection back after the match.
5. **Receiving returning players:** nothing is needed. Matches return to the selected lobby (`GetLobbyDestinationMap`)
   with the existing full map change; clients reconnect and get the lobby content from `SessionModContent`.
   `RequestLevelEnd` is ignored inside any session lobby.
6. Must not depend on the standard lobby's Blueprints or visuals (`BP_ZP_ServerLobbyLogic`, `WBP_ServerLobbyMain`).
7. Updating a lobby mod needs a server restart (or a new hosted session) to take effect.

## 6. mod.io configuration (to do on mod.io; not changed by this work)

* Add the tag option **`Lobby`** to the game's existing category tag group (the group holding `Full-Mod`,
  `Game-Mode`, `Level`, …). The game reads tags by the enum display name, case-insensitive.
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
| `WBP_MM_StartGame` | Construct → `CreateHostedLobbyChoice` |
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
* Listen host (Windows) with a lobby mod chosen in the main menu.
* Packaged startup with a lobby mod whose mod.io lookup fails: lobby still listed (state kept).
* Deferred, not implemented: fetching an older pinned file by `file_id` for clients (mismatches are reported
  instead); lobby rotation scheduler; styled hosted-lobby control in the designer.
* Pre-existing, recorded only: the server verify always requests `ModIOPlatform_LinuxServer` files (a Windows listen
  host would get Linux paks); `files?_limit=1` relies on mod.io's default ordering for "latest"; `HasUGCTagCategoryFlag`
  / `SetUGCTagCategoryFlag` use the enum value instead of the bit; `UpdateModStateFileViaModInfo` stores the current
  time as `date_updated`; a client-side `state.json` gets category `0` and `file_id` `0`; the workshop list's
  installed-mod filter compares enum names with the combo labels (`Full-Mod` vs `FullMod`).
