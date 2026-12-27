// (c) Ginger Ninja Games Ltd


#include "VR/ZeroPay_GameState_r1.h"
#include "Net/UnrealNetwork.h"
#include "VR/ZeroPay_GameInstance_r1.h"

void AZeroPay_GameState_r1::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority())
	{
		RefreshSessionModContent();
	}
}

void AZeroPay_GameState_r1::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AZeroPay_GameState_r1, SessionModContent);
	DOREPLIFETIME(AZeroPay_GameState_r1, SessionLobbyModID);
}

void AZeroPay_GameState_r1::RefreshSessionModContent()
{
	if (!HasAuthority())
	{
		return;
	}
	if (UZeroPay_GameInstance_r1* GI = GetGameInstance<UZeroPay_GameInstance_r1>())
	{
		GI->BuildSessionModContent(SessionModContent, SessionLobbyModID);
		ForceNetUpdate();
	}
}

void AZeroPay_GameState_r1::OnRep_SessionModContent()
{
	if (UZeroPay_GameInstance_r1* GI = GetGameInstance<UZeroPay_GameInstance_r1>())
	{
		GI->HandleSessionModContent(GetWorld(), SessionModContent, SessionLobbyModID);
	}
}
