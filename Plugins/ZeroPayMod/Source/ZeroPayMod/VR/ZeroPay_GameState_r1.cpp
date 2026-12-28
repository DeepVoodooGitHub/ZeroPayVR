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
	DOREPLIFETIME(AZeroPay_GameState_r1, SessionTravel);
}

void AZeroPay_GameState_r1::PublishSessionTravel(const FString& SessionID, const TArray<TPair<int64, FString>>& Mods)
{
	if (!HasAuthority())
	{
		return;
	}
	SessionTravel.Sequence++;
	SessionTravel.bActive = true;
	SessionTravel.SessionID = SessionID;
	SessionTravel.ModIDs.Reset();
	SessionTravel.ModNames.Reset();
	for (const TPair<int64, FString>& Mod : Mods)
	{
		SessionTravel.ModIDs.Add(Mod.Key);
		SessionTravel.ModNames.Add(Mod.Value);
	}
	ForceNetUpdate();
}

void AZeroPay_GameState_r1::CancelSessionTravel()
{
	if (!HasAuthority() || !SessionTravel.bActive)
	{
		return;
	}
	SessionTravel.Sequence++;
	SessionTravel.bActive = false;
	SessionTravel.SessionID.Reset();
	SessionTravel.ModIDs.Reset();
	SessionTravel.ModNames.Reset();
	ForceNetUpdate();
}

void AZeroPay_GameState_r1::OnRep_SessionTravel()
{
	if (UZeroPay_GameInstance_r1* GI = GetGameInstance<UZeroPay_GameInstance_r1>())
	{
		GI->HandleSessionTravel(GetWorld(), SessionTravel);
	}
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
