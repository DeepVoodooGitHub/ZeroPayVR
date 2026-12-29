// (c) Ginger Ninja Games Ltd

#pragma once

#include "CoreMinimal.h"
#include "AdvancedFriendsGameInstance.h"
#include "VR/ZeroPay_GameState_r1.h"
#include "ZeroPay_GameInstance_r1.generated.h"

/**
 * 
 */

class UWorld;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FZeroPayMapLoaded, UWorld*, LoadedWorld);

/* ZeroPay (2026-12-27): state of the selected lobby for the current server configuration / hosted session */
UENUM(BlueprintType)
enum class EZeroPayLobbyState : uint8
{
	Standard	UMETA(DisplayName = "Standard ZeroPay lobby"),
	Activating	UMETA(DisplayName = "Selected lobby mod being prepared"),
	Active		UMETA(DisplayName = "Selected lobby mod active"),
	Failed		UMETA(DisplayName = "Selected lobby mod failed (standard lobby in use)")
};

UCLASS()
class ZEROPAYMOD_API UZeroPay_GameInstance_r1 : public UAdvancedFriendsGameInstance
{
	GENERATED_BODY()
public:
	virtual void Init() override;
	virtual void Shutdown() override;

	// CLIENT ONLY - Trigger on clients when a map is loaded, used for travelling to process mod's (i.e. register things)
	//               Should be called "in editor" for testing mod's that have UGC's dependancies
	UPROPERTY(BlueprintAssignable, BlueprintCallable, Category = "ZeroPay|Travel")
	FZeroPayMapLoaded OnClientMapLoaded;

	// SERVER ONLY - Trigger on server when a map is loaded, used for travelling to process mod's (i.e. register things)
	//               Should be called "in editor" for testing mod's that have UGC's dependancies
	UPROPERTY(BlueprintAssignable, BlueprintCallable, Category = "ZeroPay|Travel")
	FZeroPayMapLoaded OnServerMapLoaded;

	/* >>> Selected lobby (ZeroPay, 2026-12-27; see ZeroPay_ModLifecycle.h) <<< */

	// The lobby chosen for this server configuration or hosted session (0 = the standard ZeroPay lobby). A saved
	// selection only: it does not download, mount or travel by itself.
	UPROPERTY(BlueprintReadOnly, Category = "ZeroPay|Lobby")
	int64 SelectedLobbyModID = 0;

	// Where the selection came from ("ServerConfiguration", "HostedSession")
	UPROPERTY(BlueprintReadOnly, Category = "ZeroPay|Lobby")
	FString SelectedLobbySource;

	UPROPERTY(BlueprintReadOnly, Category = "ZeroPay|Lobby")
	EZeroPayLobbyState LobbyState = EZeroPayLobbyState::Standard;

	// The selected lobby mod and its lobby dependencies, mounted and pinned while it is active
	UPROPERTY(BlueprintReadOnly, Category = "ZeroPay|Lobby")
	TArray<int64> ActiveLobbyModIDs;

	// Long package name of the active custom lobby level (empty for the standard lobby)
	UPROPERTY(BlueprintReadOnly, Category = "ZeroPay|Lobby")
	FString ActiveLobbyMap;

	// Why the selected lobby could not be used (empty when it did not fail)
	UPROPERTY(BlueprintReadOnly, Category = "ZeroPay|Lobby")
	FString LastLobbyError;

	// The lobby mod of the session (server: while active; client: as the server reports it). 0 = standard lobby.
	UPROPERTY(BlueprintReadOnly, Category = "ZeroPay|Lobby")
	int64 SessionLobbyModID = 0;

	// SERVER: the content transition in progress (ExecuteLobbyMigration .. AttemptServerTravelEvent)
	bool bContentTransitionIsLobby = false;
	bool bContentTransitionAborted = false;
	// Mods mounted when the transition began (2026-12-27): on failure, any mount outside this set that nobody owns
	// was made only for the failed transition and is released (ZeroPayLifecycle::ReleaseTransitionLeftovers).
	TSet<int64> ContentTransitionMountBaseline;
	bool bContentTransitionBaselineValid = false;

	bool bLobbyActivationAttempted = false;
	// 2026-12-29: the lobby level a hosted session is opening directly (HostSelectedLobby); checked when the next map loads
	FString PendingHostedLobbyMap;
	bool bLobbyActivationCallPending = false;
	double LobbyActivationStartSeconds = 0.0;
	TMap<int64, FString> LobbyModNames;

	// Owner identity of this game instance in the process-wide mount ownership
	FString GetContentOwnerId() const;

	// SERVER: what SessionModContent should hold (lobby + gameplay content this game instance owns)
	void BuildSessionModContent(TArray<FZeroPaySessionModContent>& OutContent, int64& OutLobbyModID) const;
	// CLIENT: keep, mount and release content to match the server's session; report version mismatches
	void HandleSessionModContent(UWorld* World, const TArray<FZeroPaySessionModContent>& Content, int64 LobbyModID);
	// Left the session (main menu, standalone): release everything and forget the active lobby
	void HandleSessionLeft();
	// CLIENT (2026-12-28): store the server's transition as this client's travel information (rejoin session and
	// destination mods), or clear it when the server cancelled the transition
	void HandleSessionTravel(UWorld* World, const FZeroPaySessionTravel& Travel);

	// SERVER (2026-12-28): the world whose mod initialisation objects have run (once per world)
	TWeakObjectPtr<UWorld> InitialisedWorld;

protected:
	UFUNCTION(BlueprintImplementableEvent, Category = "ZeroPay|Travel", meta = (DisplayName = "On Client Map Loaded"))
	void K2_OnClientMapLoaded(UWorld* LoadedWorld);

	UFUNCTION(BlueprintImplementableEvent, Category = "ZeroPay|Travel", meta = (DisplayName = "On Server Map Loaded"))
	void K2_OnServerMapLoaded(UWorld* LoadedWorld);

private:
	void HandlePostLoadMap(UWorld* LoadedWorld);
	void ReadServerLobbyConfiguration();
	// 2026-12-29: a directly hosted lobby (HostSelectedLobby) whose level did not open as a listen server
	void FailPendingHostedLobby(UWorld* World, const FString& Reason);
	void HandleTravelFailure(UWorld* World, ETravelFailure::Type FailureType, const FString& ErrorString);

	FDelegateHandle PostLoadMapHandle;
	FDelegateHandle TravelFailureHandle;
	FTimerHandle ContentRouteTimer;
	TWeakObjectPtr<UObject> AppliedTravelState;
	int32 AppliedTravelSequence = 0;
	FString LastReportedVersionMismatch;
	FString LastReportedUnverified;
};
