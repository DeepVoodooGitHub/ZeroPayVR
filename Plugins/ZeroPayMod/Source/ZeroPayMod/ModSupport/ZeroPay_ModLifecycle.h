// (c) Ginger Ninja Games Ltd

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Pak/ZeroPay_PakEngine.h"
#include "Components/ComboBoxString.h"
#include "ModSupport/ModUpload/ZeroPay_AlnumMetaCodecLibrary.h"
#include "VR/GameMode/ZeroPay_GameMode_ConfigOption.h"
#include "ZeroPay_ModLifecycle.generated.h"

class UZeroPay_GameInstance_r1;
class UZeroPayMod_DefinitionDataAsset;
class UZeroPayMod_SubscribedMod;

// Result of AddUnresolvedDependencies: one exec output each (2026-12-27 review)
UENUM(BlueprintType)
enum class EZeroPayDependencyCheck : uint8
{
	Missing		UMETA(DisplayName = "Dependencies Missing"),	// added to the dependency list: download and mount them, then check again
	Complete	UMETA(DisplayName = "All Resolved")
};

// Result of comparing the server's copy of a mod with this machine's (UZeroPay_ModLifecycleLibrary::CompareModVersions)
enum class EZeroPayVersionMatch : uint8
{
	Same,		// same release version, or the same mod.io file on the same platform
	Different,	// a different release (or one copy has a release version and the other has none)
	Unverified	// neither copy has a release version and the platforms differ: the copies cannot be identified
};

/*
 * ZeroPay mod lifecycle (2026-12-27). Architecture and rules: Docs/ZeroPay_CustomLobbies_ModLifecycle.md.
 *
 *  - Selected lobby mod + lobby dependencies: mounted when the lobby is selected (server configuration "LobbyModID",
 *    or the host's choice for a hosted session), owned in the SelectedLobby role and pinned to the mounted version
 *    until the lobby is deselected (server restart / hosted session ends). Never updated while selected.
 *  - Gameplay mods + gameplay dependencies: mounted per match, owned in the Gameplay role, released when the match
 *    returns to the lobby. Content still owned by the lobby stays mounted (shared dependencies).
 *  - A pak is unmounted only when no owner is left and nothing uses its content; it is never force-unmounted. A new
 *    match is refused while a release is still waiting, and files of a mounted mod are never replaced.
 *  - Release versions: uploads made by the ZeroPay upload pipeline carry one "zp-r1:<time>" version on every
 *    platform file, so a client can tell whether it has the same release as the server. Older uploads are
 *    compared by file id on the same platform; otherwise they are used but reported as unverified.
 *  - A lobby-pinned mod with a newer version on mod.io does not stop matches: the match uses the pinned copy and the
 *    newer version is reported. Matches stop only when content cannot be obtained or replaced (see the doc).
 */
UCLASS()
class ZEROPAYMOD_API UZeroPay_ModLifecycleLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/* >>> Mod info arrays (STRUCT_ZP_ModIoInfo or any struct with an int64 "ModID" field) <<< */

	UFUNCTION(BlueprintPure, CustomThunk, Category = "ZeroPay|Mod Lifecycle", meta = (ArrayParm = "ModInfos", DisplayName = "Mod IDs From Mod Info Array"))
	static TArray<int64> ModIDsFromModInfoArray(const TArray<int32>& ModInfos);
	DECLARE_FUNCTION(execModIDsFromModInfoArray);

	// Adds the given mods (that are not in it yet) to a mod info array, named Name
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "ZeroPay|Mod Lifecycle", meta = (ArrayParm = "ModInfos", ArrayTypeDependentParams = "ModInfos"))
	static void AppendModIDsToModInfoArray(UPARAM(ref) TArray<int32>& ModInfos, const TArray<int64>& ModIDs, const FString& Name);
	DECLARE_FUNCTION(execAppendModIDsToModInfoArray);

	/* >>> Ownership <<< */

	// Claims mounted mods for this game instance in a role. Fails (listing them) for mods that are not mounted.
	UFUNCTION(BlueprintCallable, Category = "ZeroPay|Mod Lifecycle", meta = (WorldContext = "WorldContextObject"))
	static bool ClaimModContent(const UObject* WorldContextObject, const TArray<int64>& ModIDs, EZeroPayModContentRole Role, FString& OutError);

	// Releases everything this game instance owns in a role; content nobody owns any more is unmounted once unused
	UFUNCTION(BlueprintCallable, Category = "ZeroPay|Mod Lifecycle", meta = (WorldContext = "WorldContextObject"))
	static void ReleaseModContent(const UObject* WorldContextObject, EZeroPayModContentRole Role);

	// Mounted paks, their owners, pinned versions and pending releases (diagnostics)
	UFUNCTION(BlueprintPure, Category = "ZeroPay|Mod Lifecycle")
	static FString DescribeModContent();

	/* >>> Server: match and lobby content transitions (BP_ZP_ServerLogic) <<< */

	// Start of ExecuteLobbyMigration. False (with the reason) when a new match must not start yet: content released
	// by the previous match or a deselected lobby is still unmounting.
	UFUNCTION(BlueprintCallable, Category = "ZeroPay|Mod Lifecycle", meta = (WorldContext = "WorldContextObject"))
	static bool BeginContentTransition(const UObject* WorldContextObject, FString& OutReason);

	// BPO_ModioEngine.AddModToDownload: false (with the reason) when the mod's files must not be replaced (part of the
	// selected lobby, or still mounted). The refusal is remembered and stops the transition at CommitServerTravelContent.
	UFUNCTION(BlueprintCallable, Category = "ZeroPay|Mod Lifecycle")
	static bool RequestModFileReplacement(int64 ModID, FString& OutReason);

	// Mods referenced (transitively) by the ZeroPayDefinitions of the given, mounted mods that are in neither list yet
	UFUNCTION(BlueprintCallable, Category = "ZeroPay|Mod Lifecycle")
	static TArray<int64> GetUnresolvedDependencies(const TArray<int64>& MainModIDs, const TArray<int64>& DependencyModIDs);

	// The Blueprint step for the above (one node instead of five, 2026-12-27 review): adds the dependencies the mounted
	// travel mods and dependencies need, but that DependencyModInfos does not list yet, to DependencyModInfos (named
	// "Dependency"). "Dependencies Missing" when it added any (download and mount them, then check again), else
	// "All Resolved". Deeper levels appear as each level is mounted, so the caller repeats until All Resolved.
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "ZeroPay|Mod Lifecycle", meta = (ArrayParm = "TravelModInfos,DependencyModInfos", ArrayTypeDependentParams = "DependencyModInfos", ExpandEnumAsExecs = "Result"))
	static void AddUnresolvedDependencies(EZeroPayDependencyCheck& Result, const TArray<int32>& TravelModInfos, UPARAM(ref) TArray<int32>& DependencyModInfos);
	DECLARE_FUNCTION(execAddUnresolvedDependencies);

	// AttemptServerTravelEvent, before clients are told: refuses the transition if an update was refused, validates a
	// selected lobby, then claims the content (SelectedLobby while the lobby is being activated, Gameplay otherwise).
	UFUNCTION(BlueprintCallable, Category = "ZeroPay|Mod Lifecycle", meta = (WorldContext = "WorldContextObject"))
	static bool CommitServerTravelContent(const UObject* WorldContextObject, const TArray<int64>& TravelModIDs, FString& OutReason);

	// ResetServer (failed transition): releases the gameplay content and any listed mod nobody owns. A selected lobby
	// that was being activated is marked failed, so the standard lobby is used and the activation is not retried.
	UFUNCTION(BlueprintCallable, Category = "ZeroPay|Mod Lifecycle", meta = (WorldContext = "WorldContextObject"))
	static void ReleaseServerTravelContent(const UObject* WorldContextObject, const TArray<int64>& ModIDs);

	// ServerLogic UpdateUI, error status (a download or verification failed): the transition in progress is stopped
	// and never continues. A selected lobby that was being activated is marked failed (standard lobby, no retry).
	UFUNCTION(BlueprintCallable, Category = "ZeroPay|Mod Lifecycle", meta = (WorldContext = "WorldContextObject"))
	static void AbortContentTransition(const UObject* WorldContextObject, const FString& Reason);

	// ServerLogic AttemptServerTravelEvent, after CommitServerTravelContent succeeded and before OnServerTravel
	// (2026-12-28): records the destination as the server's travel information (game instance SetTravelInformation)
	// and publishes it to clients (GameState SessionTravel), so every lobby gets the same client travel handling.
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "ZeroPay|Mod Lifecycle", meta = (WorldContext = "WorldContextObject", ArrayParm = "TravelModInfos"))
	static void PublishServerTravel(const UObject* WorldContextObject, const TArray<int32>& TravelModInfos);
	DECLARE_FUNCTION(execPublishServerTravel);
	// The same with mod ids only (names become "UGC<id>"); for tools and tests
	UFUNCTION(BlueprintCallable, Category = "ZeroPay|Mod Lifecycle", meta = (WorldContext = "WorldContextObject"))
	static void PublishServerTravelModIDs(const UObject* WorldContextObject, const TArray<int64>& ModIDs);
	// The mod ids of this game instance's travel information (empty when none is set)
	UFUNCTION(BlueprintPure, Category = "ZeroPay|Mod Lifecycle", meta = (WorldContext = "WorldContextObject"))
	static TArray<int64> GetTravelInformationModIDs(const UObject* WorldContextObject);

	// Game mode initialisation (ExecuteMountedUGCInitObjectsEvent, server) (2026-12-28): runs the InitUGCObject of
	// every mod that belongs to this world, once per world: the gameplay content (main mods and dependencies, shared
	// ones included) in a match level, the selected lobby's content in the active custom lobby, nothing in the
	// standard lobby. Lobby-only mods are never initialised in a match because they stay mounted. Returns false only
	// in the editor when the lifecycle knows no content for the world (the caller keeps its editor test path).
	UFUNCTION(BlueprintCallable, Category = "ZeroPay|Mod Lifecycle", meta = (WorldContext = "WorldContextObject"))
	static bool RunWorldInitObjects(const UObject* WorldContextObject);

	// Client (2026-12-28): what to do when session content is missing or different (HandleSessionModContent)
	enum class EContentRoute : uint8 { None, Disconnect, MainMenuRejoin };
	static EContentRoute DecideContentRoute(bool bInLobby, bool bTravelPublished, bool bEnteringLobby, int32 LobbyProblems, int32 LobbyVersionProblems, int32 GameProblems);

	// The mods that belong to a world (see RunWorldInitObjects), sorted, without duplicates
	static TArray<int64> SelectWorldContent(bool bMatchWorld, bool bActiveLobbyWorld, const TArray<int64>& GameplayOwned, const TArray<int64>& LobbyMods);
	// The mods of the list whose ZeroPayDefinition names an InitUGCObject
	static TArray<int64> FilterModsWithInitObject(const TArray<int64>& ModIDs);

	// Game instance travel information (its Blueprint SetTravelInformation / ClearTravelInformation)
	static bool SetTravelInformation(UObject* GameInstance, const FString& SessionID, const TArray<TPair<int64, FString>>& Mods);
	static bool ClearTravelInformation(UObject* GameInstance);

	// End of a match (ReturnToLobby / ReleaseTravelMods): releases the gameplay content, keeps the lobby's
	UFUNCTION(BlueprintCallable, Category = "ZeroPay|Mod Lifecycle", meta = (WorldContext = "WorldContextObject"))
	static void ReleaseGameplayContent(const UObject* WorldContextObject);

	// Where matches return to: the active custom lobby level, or the standard ZeroPay lobby
	UFUNCTION(BlueprintPure, Category = "ZeroPay|Mod Lifecycle", meta = (WorldContext = "WorldContextObject"))
	static FString GetLobbyDestinationMap(const UObject* WorldContextObject);

	// True if the world is this session's lobby (the active custom lobby, or the standard lobby otherwise)
	UFUNCTION(BlueprintPure, Category = "ZeroPay|Mod Lifecycle")
	static bool IsSessionLobbyWorld(const UWorld* World);

	// True if the world is a match level from a mod (a UGC level that is not this session's lobby)
	UFUNCTION(BlueprintPure, Category = "ZeroPay|Mod Lifecycle")
	static bool IsMatchLevel(const UWorld* World);

	/* >>> Lobby selection <<< */

	// Selects the lobby for the next hosted session (0 = standard). A saved choice: nothing is downloaded or mounted
	// until the session starts (HostSelectedLobby for hosted sessions). Ignored while a selected lobby is active.
	UFUNCTION(BlueprintCallable, Category = "ZeroPay|Mod Lifecycle", meta = (WorldContext = "WorldContextObject"))
	static bool SelectLobby(const UObject* WorldContextObject, int64 LobbyModID, const FString& Source, FString& OutMessage);

	UFUNCTION(BlueprintPure, Category = "ZeroPay|Mod Lifecycle", meta = (WorldContext = "WorldContextObject"))
	static int64 GetSelectedLobbyModID(const UObject* WorldContextObject);

	// Installed mods whose mod.io tags include "Lobby"
	UFUNCTION(BlueprintCallable, Category = "ZeroPay|Mod Lifecycle")
	static TArray<int64> GetInstalledLobbyMods(TArray<FString>& OutNames);

	// Hosted sessions: adds the lobby choice (standard lobby + installed lobby mods) to a menu panel. Changing it
	// selects the lobby for the next hosted session. Hidden when no lobby mod is installed. Returns the combo box.
	// On a canvas root, Position is the offset from the bottom centre; other panels append it.
	/* >>> Lobby panels (restoring the host's previous selection; nothing is downloaded, mounted or launched) <<< */

	// The installed mod (Saved/Mods state) with this ID, or null
	UFUNCTION(BlueprintCallable, Category = "ZeroPay|Mod Lifecycle")
	static UZeroPayMod_SubscribedMod* FindInstalledMod(UObject* Outer, int64 ModID);

	// The option with its value replaced by the matching entry of Values (by name), if there is one
	UFUNCTION(BlueprintPure, Category = "ZeroPay|Mod Lifecycle")
	static FZeroPaySimpleMeta ApplyConfigOptionValue(const FZeroPaySimpleMeta& Option, const TArray<FZeroPay_GameMode_ConfigOption>& Values);

	// True if every option in Values is shown with the same value (by name, case-insensitive)
	UFUNCTION(BlueprintPure, Category = "ZeroPay|Mod Lifecycle")
	static bool ConfigOptionsMatch(const TArray<FZeroPaySimpleMeta>& Shown, const TArray<FZeroPay_GameMode_ConfigOption>& Values);

	UFUNCTION(BlueprintCallable, Category = "ZeroPay|Mod Lifecycle")
	static UComboBoxString* CreateHostedLobbyChoice(UUserWidget* Menu, FVector2D Position, FVector2D Size);

	// Main menu "Host Game" (2026-12-29): opens the selected lobby mod directly as the listen server's lobby, without
	// the standard lobby first. Mounts the installed lobby and its transitive dependencies (GetUnresolvedDependencies;
	// nothing is downloaded), activates it like a lobby migration's commit (ActivateSelectedLobby: definition checks,
	// SelectedLobby claims, pinned versions, ActiveLobbyMap), then opens its persistent level with ?listen. Returns
	// false only when the standard lobby is selected (the caller opens it). On any failure nothing is opened: the
	// player stays in (or returns to) the main menu, everything it mounted or claimed is released, and the reason goes
	// to the in-game log and GI.LastLobbyError. Hosting can be retried at once.
	UFUNCTION(BlueprintCallable, Category = "ZeroPay|Mod Lifecycle", meta = (WorldContext = "WorldContextObject"))
	static bool HostSelectedLobby(const UObject* WorldContextObject);

	// True while the server prepares its selected lobby (ExecuteLobbyMigration .. commit). BPO_ModioEngine.GetModWithMap
	// accepts a Lobby-only mod as the level to travel to only then, never as a match level (2026-12-29).
	UFUNCTION(BlueprintPure, Category = "ZeroPay|Mod Lifecycle", meta = (WorldContext = "WorldContextObject"))
	static bool IsLobbyActivationInProgress(const UObject* WorldContextObject);

	// True if the mod is a lobby mod (installed copy tagged "Lobby", or mounted definition with the Lobby category)
	UFUNCTION(BlueprintPure, Category = "ZeroPay|Mod Lifecycle")
	static bool IsLobbyMod(int64 ModID);

	// InitialiseZeroPayVR (server), before the server logic is spawned: adds the active lobby's content to the mods the
	// session advertises (the game instance's ModIDs), so late joiners get the lobby with the match content
	static void AdvertiseLobbyContent(UWorld* World);

	// InitialiseZeroPayVR (server), after the server logic is spawned: in the standard lobby, starts the selected lobby
	// once per selection (falls back to the standard lobby on failure, never retries in a loop)
	static void HandleServerLevelInitialised(AActor* ServerLogic);

	/* >>> Helpers <<< */
	static UZeroPay_GameInstance_r1* GetZeroPayGameInstance(const UObject* WorldContextObject);
	static UZeroPayMod_DefinitionDataAsset* LoadModDefinition(int64 ModID);
	static FString GetInstalledVersion(int64 ModID);
	static void GetInstalledVersionInfo(int64 ModID, FString& OutVersion, int64& OutFileID);
	static bool IsReleaseVersion(const FString& Version);
	// Compares the server's copy of a mod with this machine's (2026-12-27 review): release versions identify a release
	// on every platform; a file id identifies a copy on the same platform; anything else cannot be verified
	static EZeroPayVersionMatch CompareModVersions(int64 ModID, const FString& ServerVersion, int64 ServerFileID, FModioPlatform ServerPlatform, FString& OutLocalVersion);
	static void RefreshSessionModContent(UWorld* World);

	// Reads / appends the (ModID, Name) entries of a mod info array property on an object (e.g. the game instance's
	// "ModIDs" Blueprint variable)
	static bool ReadModInfoProperty(UObject* Object, FName PropertyName, TArray<TPair<int64, FString>>& OutEntries);
	static bool AppendModInfoProperty(UObject* Object, FName PropertyName, const TArray<TPair<int64, FString>>& Entries);

private:
	static TArray<FString> PendingRefusals;

	// Shared by the lobby migration's commit and HostSelectedLobby: checks the lobby's definition (Lobby category,
	// persistent level), claims IDs for the SelectedLobby role (pinning their versions) and makes the lobby Active.
	// GI->LobbyState must be Activating. False with the reason; the caller cleans up (the claims are not released here).
	static bool ActivateSelectedLobby(const UObject* WorldContextObject, UZeroPay_GameInstance_r1* GI, const TArray<int64>& IDs, FString& OutReason);
};

// The hosted-session lobby choice (see UZeroPay_ModLifecycleLibrary::CreateHostedLobbyChoice)
UCLASS()
class ZEROPAYMOD_API UZeroPayHostedLobbyChoice : public UComboBoxString
{
	GENERATED_BODY()

public:
	void Populate();

	// 2026-12-29: mods installed, updated or removed while the menu is open (Workshop) appear without a restart. Bound
	// to BPO_ModioEngine.Client_ModListChange (broadcast after subscriptions, validations and unsubscribes); the list
	// is rebuilt only when the installed lobby mods differ. Polls every 3 s only if that event cannot be found.
	void StartWatchingInstalledLobbies();

	UPROPERTY()
	TArray<int64> LobbyModIDs;

private:
	UFUNCTION()
	void HandleLobbySelectionChanged(FString SelectedItem, ESelectInfo::Type SelectionType);

	UFUNCTION()
	void RefreshIfInstalledLobbiesChanged();

	TArray<FString> ShownLobbyNames;
	FTimerHandle WatchTimer;
};
