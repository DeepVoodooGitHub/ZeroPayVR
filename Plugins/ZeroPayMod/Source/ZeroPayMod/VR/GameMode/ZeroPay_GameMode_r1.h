// (c) Ginger Ninja Games Ltd

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameMode.h"
#include "UObject/ObjectKey.h"
#include "Items/Interfaces/ZeroPay_VRItem_Interface_r1.h"
#include "VR/ZeroPay_VRCharacterBase_r1.h"
#include "ZeroPay_GameMode_r1.generated.h"

class AZeroPay_VRCharacter_r1;
class UGripMotionControllerComponent;

/** Why a mod asked for its level to end (passed to RequestLevelEnd and on to whoever completes the transition). */
UENUM(BlueprintType)
enum class EZeroPayLevelEndReason : uint8
{
	Completed	UMETA(DisplayName = "Completed"),	// The mode's own end condition (e.g. match end phase finished)
	TimeLimit	UMETA(DisplayName = "Time Limit"),
	ScoreLimit	UMETA(DisplayName = "Score Limit"),
	Aborted		UMETA(DisplayName = "Aborted")		// e.g. not enough players to continue
};

/** Where the level is in ending. Requested != completed: completing the transition belongs to the framework consumer. */
UENUM(BlueprintType)
enum class EZeroPayLevelEndState : uint8
{
	Running			UMETA(DisplayName = "Running"),			// No end requested
	EndRequested	UMETA(DisplayName = "End Requested"),	// A mod called RequestLevelEnd; waiting for the framework to move on
	Completing		UMETA(DisplayName = "Completing")		// The framework consumer has started the transition (BeginLevelEndTransition)
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FZeroPayLevelEndRequestedSignature, EZeroPayLevelEndReason, Reason);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FZeroPayPlayerDiedSignature, AController*, Player, APawn*, DeadPawn, AController*, Killer, AActor*, DamageCauser);

/**
 *
 */
UCLASS()
class ZEROPAYMOD_API AZeroPay_GameMode_r1 : public AGameMode
{
	GENERATED_BODY()
	
public:
	virtual void PostInitializeComponents() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	virtual void InitGameState() override;
	
	virtual void StartPlay() override;

	// SERVER ONLY - Called during early mode game-mode initialise; game-state, game instance is valid and world should
	// be valid but objects within it (and all player actors) may not exist or be initialised
	// Used to generally process configuration and such things; shouldn't do any game-logic here just register things
	UFUNCTION(BlueprintImplementableEvent, Category = "ZeroPay|GameMode")
	void ZeroPayInitGameMode();

	// SERVER ONLY - Called before BeginPlay() occurs on any in world actors, used to initialise the game-mode
	// or other related logic operations. 
	UFUNCTION(BlueprintImplementableEvent, Category = "ZeroPay|GameMode")
	void ZeroPayStartPlay();

	void HandleSeamlessTravelPlayer(AController*& C) override;

	// INTERNAL - Used for Item Spawn Logic
	UFUNCTION(BlueprintImplementableEvent, Category = "ZeroPay|GameMode")
	AActor* Internal_SpawnActor(const FString& ItemID, AZeroPay_VRCharacterBase_r1* OwningCharacter, UGripMotionControllerComponent* GripMotionController, EZeroPayVRItemDefaultSpawnLocation SpawnLocation, int SpawnLocationIndex, EZeroPayVRItemSpawnCollision SpawnCollision);

	// INTERNAL - Used for Item Spawn Logic
	UFUNCTION(BlueprintImplementableEvent, Category = "ZeroPay|GameMode")
	AActor* Internal_SpawnItem(const FString& ItemID, AZeroPay_VRCharacterBase_r1* OwningCharacter, UGripMotionControllerComponent* GripMotionController, EZeroPayVRItemDefaultSpawnLocation SpawnLocation, int SpawnLocationIndex, EZeroPayVRItemSpawnCollision SpawnCollision);

	// INTERNAL - Used within main code base to grab a specific actor cleanly
	UFUNCTION(BlueprintImplementableEvent, Category = "ZeroPay|GameMode")
	bool Internal_GrabActor( AZeroPay_VRCharacterBase_r1* OwningCharacter, UGripMotionControllerComponent* GripMotionController, EZeroPayVRItemDefaultSpawnLocation SpawnLocation, int SpawnLocationIndex, EZeroPayVRItemSpawnCollision SpawnCollision, AActor* SpawnedActor);

	// ---- Level end (mod -> framework) ----

	// SERVER ONLY - A mod calls this when its level is over and the server should move on. This only REQUESTS the
	// end: it records the reason, broadcasts OnLevelEndRequested and returns. Completing the transition (lobby, next
	// map, ...) is the job of the framework consumer bound to OnLevelEndRequested, which calls
	// BeginLevelEndTransition when it starts. Repeat requests are ignored. Returns true if this call made the request.
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "ZeroPay|GameMode|LevelEnd")
	bool RequestLevelEnd(EZeroPayLevelEndReason Reason);

	// SERVER ONLY - For the framework consumer: marks that the transition requested by RequestLevelEnd has started.
	// Returns false if no end was requested or the transition already started.
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "ZeroPay|GameMode|LevelEnd")
	bool BeginLevelEndTransition();

	UFUNCTION(BlueprintPure, Category = "ZeroPay|GameMode|LevelEnd")
	bool IsLevelEndRequested() const { return LevelEndState != EZeroPayLevelEndState::Running; }

	UFUNCTION(BlueprintPure, Category = "ZeroPay|GameMode|LevelEnd")
	EZeroPayLevelEndState GetLevelEndState() const { return LevelEndState; }

	UFUNCTION(BlueprintPure, Category = "ZeroPay|GameMode|LevelEnd")
	EZeroPayLevelEndReason GetLevelEndReason() const { return LevelEndReason; }

	// SERVER ONLY - Fired once, when a mod first calls RequestLevelEnd.
	UPROPERTY(BlueprintAssignable, Category = "ZeroPay|GameMode|LevelEnd")
	FZeroPayLevelEndRequestedSignature OnLevelEndRequested;

	// SERVER ONLY - The framework's decision on what follows a level end, called once by RequestLevelEnd (after
	// OnLevelEndRequested). BP_ZP_GameMode_r1 implements it (return to the lobby); future policies such as restarting
	// the level or map rotation belong here too. The C++ default only logs. Mods should not need to override it.
	UFUNCTION(BlueprintNativeEvent, BlueprintAuthorityOnly, Category = "ZeroPay|GameMode|LevelEnd")
	void HandleLevelEndRequested(EZeroPayLevelEndReason Reason);

	// The standard server lobby map's short name (Project Settings > Maps & Modes > Server Default Map). Matches return
	// to the selected lobby: ZeroPay_ModLifecycleLibrary::GetLobbyDestinationMap.
	UFUNCTION(BlueprintPure, Category = "ZeroPay|GameMode|LevelEnd")
	static FString GetServerLobbyMapName();

	// True if this game mode's world is this session's lobby (the active custom lobby, or the standard lobby)
	UFUNCTION(BlueprintPure, Category = "ZeroPay|GameMode|LevelEnd")
	bool IsServerLobbyLevel() const;

	// ---- Player death (framework -> mods) ----

	// SERVER ONLY - Called by the framework character when a human player's character dies (after it has been
	// replaced by a spectator). Broadcasts OnPlayerDied once per dead pawn: repeat calls for the same pawn are ignored.
	// Bots are not reported here (their AI controller has OnBotDeath).
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "ZeroPay|GameMode|Players")
	void NotifyPlayerDied(AController* Player, APawn* DeadPawn, AController* Killer, AActor* DamageCauser);

	// SERVER ONLY - A human player died. DeadPawn may already be destroyed (test it with IsValid); Killer and
	// DamageCauser may be null. Respawning is up to the mod.
	UPROPERTY(BlueprintAssignable, Category = "ZeroPay|GameMode|Players")
	FZeroPayPlayerDiedSignature OnPlayerDied;

protected:
	// SERVER ONLY - Fired once the map this GameMode lives in has finished loading
	UFUNCTION(BlueprintImplementableEvent, Category = "ZeroPay|GameMode", meta = (DisplayName = "On Post Load Map"))
	void OnPostLoadMap();
private:
	void HandlePostLoadMap(UWorld* LoadedWorld);

	FDelegateHandle PostLoadMapHandle;

	EZeroPayLevelEndState LevelEndState = EZeroPayLevelEndState::Running;
	EZeroPayLevelEndReason LevelEndReason = EZeroPayLevelEndReason::Completed;

	// Last pawn reported dead per controller, so one death gives one OnPlayerDied (identity only, never dereferenced)
	TMap<TWeakObjectPtr<AController>, FObjectKey> LastReportedDeadPawn;
};
