// (c) Ginger Ninja Games Ltd

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameState.h"
#include "ModSupport/ZeroPay_ModGlobal.h"
#include "ZeroPay_GameState_r1.generated.h"

/* ZeroPay (2026-12-27): one mod the server's session uses, as replicated to clients */
USTRUCT(BlueprintType)
struct FZeroPaySessionModContent
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "ZeroPay|Mods")
	int64 ModID = 0;

	// Release version of the server's copy ("" when it predates version tracking)
	UPROPERTY(BlueprintReadOnly, Category = "ZeroPay|Mods")
	FString Version;

	// mod.io file id of the server's copy and the platform it was downloaded for (2026-12-27 review): a client on
	// the same platform can verify a copy without a release version by its file id
	UPROPERTY(BlueprintReadOnly, Category = "ZeroPay|Mods")
	int64 FileID = 0;

	UPROPERTY(BlueprintReadOnly, Category = "ZeroPay|Mods")
	FModioPlatform Platform = FModioPlatform::ModIOPlatform_Windows;

	// True for the selected lobby mod and its lobby dependencies; false for the current match's gameplay content
	UPROPERTY(BlueprintReadOnly, Category = "ZeroPay|Mods")
	bool bSelectedLobby = false;
};

/* ZeroPay (2026-12-28): the server transition in progress, as replicated to clients. Published when the transition is
   committed (ServerLogic AttemptServerTravelEvent, before OnServerTravel); every client stores it as its travel
   information (where to rejoin and which mods to download) before it can be sent to the main menu. */
USTRUCT(BlueprintType)
struct FZeroPaySessionTravel
{
	GENERATED_BODY()

	// Changes with every publish or cancel in this world (clients apply each value once)
	UPROPERTY(BlueprintReadOnly, Category = "ZeroPay|Travel")
	int32 Sequence = 0;

	// False when no transition is in progress, or the last one was cancelled after an error
	UPROPERTY(BlueprintReadOnly, Category = "ZeroPay|Travel")
	bool bActive = false;

	// The server's session (rejoin target)
	UPROPERTY(BlueprintReadOnly, Category = "ZeroPay|Travel")
	FString SessionID;

	// The destination's mods (main mods and their dependencies), with the names the server uses
	UPROPERTY(BlueprintReadOnly, Category = "ZeroPay|Travel")
	TArray<int64> ModIDs;

	UPROPERTY(BlueprintReadOnly, Category = "ZeroPay|Travel")
	TArray<FString> ModNames;
};

/**
 * 
 */
UCLASS()
class ZEROPAYMOD_API AZeroPay_GameState_r1 : public AGameState
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// The mods this server session uses (selected lobby, lobby dependencies, current match). Clients keep, mount and
	// release their copies from it, and check that their versions match the server's.
	UPROPERTY(ReplicatedUsing = OnRep_SessionModContent, BlueprintReadOnly, Category = "ZeroPay|Mods")
	TArray<FZeroPaySessionModContent> SessionModContent;

	// The selected lobby mod (0 = the standard ZeroPay lobby)
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "ZeroPay|Mods")
	int64 SessionLobbyModID = 0;

	// The server transition in progress (see FZeroPaySessionTravel)
	UPROPERTY(ReplicatedUsing = OnRep_SessionTravel, BlueprintReadOnly, Category = "ZeroPay|Travel")
	FZeroPaySessionTravel SessionTravel;

	// SERVER: rebuild SessionModContent from the game instance's mount ownership
	void RefreshSessionModContent();

	// SERVER: publish / cancel the transition in progress
	void PublishSessionTravel(const FString& SessionID, const TArray<TPair<int64, FString>>& Mods);
	void CancelSessionTravel();

protected:
	UFUNCTION()
	void OnRep_SessionModContent();

	UFUNCTION()
	void OnRep_SessionTravel();
};
