// (c) Ginger Ninja Games Ltd

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameState.h"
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

	// True for the selected lobby mod and its lobby dependencies; false for the current match's gameplay content
	UPROPERTY(BlueprintReadOnly, Category = "ZeroPay|Mods")
	bool bSelectedLobby = false;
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

	// SERVER: rebuild SessionModContent from the game instance's mount ownership
	void RefreshSessionModContent();

protected:
	UFUNCTION()
	void OnRep_SessionModContent();
};
