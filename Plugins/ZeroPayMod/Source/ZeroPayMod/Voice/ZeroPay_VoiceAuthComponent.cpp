// (c) Ginger Ninja Games Ltd

#include "Voice/ZeroPay_VoiceAuthComponent.h"

#include "Voice/ZeroPay_VoiceTokenService.h"
#include "Engine/NetConnection.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "TimerManager.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonWriter.h"
#include "OnlineSubsystem.h"
#include "IOnlineSubsystemEOS.h"
#include "IEOSSDKManager.h"
#include "VoiceChat.h"
#include "eos_sdk.h"
#include "eos_connect.h"

namespace ZeroPayVoiceAuth
{
	// Server-side limits per player connection.
	static constexpr double ServerMinIntervalSeconds = 2.0;
	static constexpr double ServerWindowSeconds = 600.0;
	static constexpr int32 ServerMaxRequestsPerWindow = 12;
	static constexpr int32 MaxIdTokenLength = 16 * 1024;
	// Re-prompting a player who has no credentials (e.g. on respawn after a failure) at most this often.
	static constexpr double ServerReconnectPromptSeconds = 30.0;

	// Client-side retry/backoff after a failure or an unexpected room disconnect.
	static constexpr double ClientMinIntervalSeconds = 2.0;
	static constexpr int32 ClientMaxRetries = 6;

	static EOS_HConnect GetConnectHandle()
	{
		IOnlineSubsystem* OSS = IOnlineSubsystem::Get(TEXT("EIK"));
		if (!OSS)
		{
			return nullptr;
		}
		const IEIKPlatformHandlePtr Platform = static_cast<IOnlineSubsystemEOS*>(OSS)->GetEOSPlatformHandle();
		if (!Platform.IsValid() || !static_cast<EOS_HPlatform>(*Platform))
		{
			return nullptr;
		}
		return EOS_Platform_GetConnectInterface(*Platform);
	}

	static FString ProductUserIdToString(EOS_ProductUserId Id)
	{
		if (!Id || EOS_ProductUserId_IsValid(Id) != EOS_TRUE)
		{
			return FString();
		}
		char Buffer[EOS_PRODUCTUSERID_MAX_LENGTH + 1] = {};
		int32_t Length = sizeof(Buffer);
		return EOS_ProductUserId_ToString(Id, Buffer, &Length) == EOS_EResult::EOS_Success ? FString(UTF8_TO_TCHAR(Buffer)) : FString();
	}

	/** Public IPv4 only; EOS uses it for region selection. Private, loopback and CGNAT addresses are omitted. */
	static bool IsPublicIPv4(const FString& Address)
	{
		TArray<FString> Parts;
		if (Address.ParseIntoArray(Parts, TEXT("."), false) != 4)
		{
			return false;
		}
		int32 O[4];
		for (int32 i = 0; i < 4; ++i)
		{
			if (Parts[i].IsEmpty() || !Parts[i].IsNumeric())
			{
				return false;
			}
			O[i] = FCString::Atoi(*Parts[i]);
			if (O[i] < 0 || O[i] > 255)
			{
				return false;
			}
		}
		if (O[0] == 0 || O[0] == 10 || O[0] == 127 || O[0] >= 224) return false;
		if (O[0] == 172 && O[1] >= 16 && O[1] <= 31) return false;
		if (O[0] == 192 && O[1] == 168) return false;
		if (O[0] == 169 && O[1] == 254) return false;
		if (O[0] == 100 && O[1] >= 64 && O[1] <= 127) return false;
		return true;
	}
}

UZeroPay_VoiceAuthComponent::UZeroPay_VoiceAuthComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UZeroPay_VoiceAuthComponent::BeginPlay()
{
	Super::BeginPlay();

	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (PC && PC->IsLocalController() && !IsRunningDedicatedServer())
	{
		if (IVoiceChat* VoiceChat = IVoiceChat::Get())
		{
			ChannelExitedHandle = VoiceChat->OnVoiceChatChannelExited().AddUObject(this, &UZeroPay_VoiceAuthComponent::OnVoiceChannelExited);
		}
	}
}

void UZeroPay_VoiceAuthComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Invalidate every in-flight server request for this player (disconnect, travel, destruction).
	++AuthGeneration;
	AuthorizedRoom.Reset();
	bRequestInFlight = false;
	bCredentialsDelivered = false;

	if (ChannelExitedHandle.IsValid())
	{
		if (IVoiceChat* VoiceChat = IVoiceChat::Get())
		{
			VoiceChat->OnVoiceChatChannelExited().Remove(ChannelExitedHandle);
		}
		ChannelExitedHandle.Reset();
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RetryTimer);
	}
	PendingResult.Unbind();
	Super::EndPlay(EndPlayReason);
}

// ---------------------------------------------------------------------------------------------------------------------
// Server
// ---------------------------------------------------------------------------------------------------------------------

bool UZeroPay_VoiceAuthComponent::AuthorizeVoiceChannel(const FString& ChannelLabel, FString& OutRoomName)
{
	OutRoomName.Reset();
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	UZeroPay_VoiceTokenService* Service = UZeroPay_VoiceTokenService::Get(this);
	if (!PC || !PC->HasAuthority() || PC->IsLocalController() || !IsRunningDedicatedServer() || !Service)
	{
		// Listen-server hosts and standalone games are not trusted to hold private EOS credentials: no voice.
		RevokeVoiceAuthorization();
		return false;
	}

	const FString Room = Service->MakeRoomName(ChannelLabel);
	OutRoomName = Room;
	const double Now = FPlatformTime::Seconds();

	if (Room == AuthorizedRoom)
	{
		// Same room (respawn, pawn change): membership is tied to the player, not the pawn. Keep it.
		if (bCredentialsDelivered || bRequestInFlight)
		{
			return false;
		}
		// No credentials yet (earlier failure, or the client gave up): re-prompt, throttled so that rapid respawns
		// cannot drive token requests.
		if (Now - LastConnectPromptTime < ZeroPayVoiceAuth::ServerReconnectPromptSeconds)
		{
			return false;
		}
		LastConnectPromptTime = Now;
		return true;
	}

	// New or different room: supersedes any earlier authorisation and in-flight request.
	++AuthGeneration;
	AuthorizedRoom = Room;
	bRequestInFlight = false;
	bCredentialsDelivered = false;
	LastConnectPromptTime = Now;
	return true;
}

void UZeroPay_VoiceAuthComponent::RevokeVoiceAuthorization()
{
	++AuthGeneration;
	AuthorizedRoom.Reset();
	bRequestInFlight = false;
	bCredentialsDelivered = false;
}

FString UZeroPay_VoiceAuthComponent::GetPlayerProductUserId(const APlayerController* PC)
{
	const APlayerState* PS = PC ? PC->PlayerState.Get() : nullptr;
	if (!PS || !PS->GetUniqueId().IsValid())
	{
		return FString();
	}
	// EIK net ids print as "<EpicAccountId>|<ProductUserId>"; the Product User ID is the part after the last '|'.
	FString Id = PS->GetUniqueId().ToString();
	FString Left, Right;
	if (Id.Split(TEXT("|"), &Left, &Right, ESearchCase::CaseSensitive, ESearchDir::FromEnd))
	{
		Id = Right;
	}
	return Id;
}

FString UZeroPay_VoiceAuthComponent::GetPublicClientIp(const UNetConnection* Connection)
{
	if (!Connection)
	{
		return FString();
	}
	const FString Address = const_cast<UNetConnection*>(Connection)->LowLevelGetRemoteAddress(false);
	return ZeroPayVoiceAuth::IsPublicIPv4(Address) ? Address : FString();
}

bool UZeroPay_VoiceAuthComponent::ServerPassesRateLimit()
{
	const double Now = FPlatformTime::Seconds();
	RecentRequestTimes.RemoveAll([Now](double T) { return Now - T > ZeroPayVoiceAuth::ServerWindowSeconds; });
	if (RecentRequestTimes.Num() > 0 && Now - RecentRequestTimes.Last() < ZeroPayVoiceAuth::ServerMinIntervalSeconds)
	{
		return false;
	}
	if (RecentRequestTimes.Num() >= ZeroPayVoiceAuth::ServerMaxRequestsPerWindow)
	{
		return false;
	}
	RecentRequestTimes.Add(Now);
	return true;
}

bool UZeroPay_VoiceAuthComponent::ServerIsRequestStillValid(int32 Generation, const TWeakObjectPtr<UNetConnection>& Connection, const FString& ProductUserId) const
{
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	const UNetConnection* Current = PC ? PC->GetNetConnection() : nullptr;
	return Generation == AuthGeneration
		&& !AuthorizedRoom.IsEmpty()
		&& Connection.IsValid()
		&& Current == Connection.Get()
		&& Current->GetConnectionState() == USOCK_Open
		&& GetPlayerProductUserId(PC) == ProductUserId;
}

void UZeroPay_VoiceAuthComponent::ServerReply(bool bSuccess, bool bRetryable, const FString& RoomName, const FString& RoomData)
{
	bCredentialsDelivered = bSuccess;
	ClientVoiceCredentials(bSuccess, bRetryable, RoomName, RoomData);
}

void UZeroPay_VoiceAuthComponent::ServerRequestVoiceCredentials_Implementation(const FString& IdToken)
{
	UZeroPay_VoiceTokenService* Service = UZeroPay_VoiceTokenService::Get(this);
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!Service || !PC || AuthorizedRoom.IsEmpty())
	{
		ServerReply(false, false);
		return;
	}
	if (IdToken.IsEmpty() || IdToken.Len() > ZeroPayVoiceAuth::MaxIdTokenLength)
	{
		ServerReply(false, false);
		return;
	}
	if (bRequestInFlight || !ServerPassesRateLimit())
	{
		ServerReply(false, true);
		return;
	}

	UNetConnection* Connection = PC->GetNetConnection();
	const FString ClaimedProductUserId = GetPlayerProductUserId(PC);
	if (!Connection || ClaimedProductUserId.IsEmpty())
	{
		ServerReply(false, false);
		return;
	}

	const int32 Generation = AuthGeneration;
	const FString Room = AuthorizedRoom;
	const FString ClientIp = GetPublicClientIp(Connection);
	const TWeakObjectPtr<UNetConnection> WeakConnection(Connection);
	const TWeakObjectPtr<UZeroPay_VoiceAuthComponent> WeakThis(this);
	bRequestInFlight = true;

	Service->VerifyIdToken(ClaimedProductUserId, IdToken,
		[WeakThis, Generation, WeakConnection, ClaimedProductUserId, Room, ClientIp](bool bVerified, const FString& VerifiedProductUserId)
		{
			UZeroPay_VoiceAuthComponent* This = WeakThis.Get();
			if (!This || !This->ServerIsRequestStillValid(Generation, WeakConnection, ClaimedProductUserId))
			{
				if (This && Generation == This->AuthGeneration)
				{
					This->bRequestInFlight = false;
				}
				return; // player left, travelled, was re-authorised or changed identity: drop silently
			}
			if (!bVerified || VerifiedProductUserId.IsEmpty())
			{
				This->bRequestInFlight = false;
				UE_LOG(LogZeroPayVoice, Warning, TEXT("Voice request refused: EOS identity verification failed for a connected player."));
				This->ServerReply(false, false);
				return;
			}
			UZeroPay_VoiceTokenService* Svc = UZeroPay_VoiceTokenService::Get(This);
			if (!Svc)
			{
				This->bRequestInFlight = false;
				This->ServerReply(false, false);
				return;
			}
			Svc->CreateRoomToken(Room, VerifiedProductUserId, ClientIp,
				[WeakThis, Generation, WeakConnection, ClaimedProductUserId, Room, VerifiedProductUserId](bool bSuccess, const FString& ClientBaseUrl, const FString& ParticipantToken)
				{
					UZeroPay_VoiceAuthComponent* Inner = WeakThis.Get();
					if (!Inner || !Inner->ServerIsRequestStillValid(Generation, WeakConnection, ClaimedProductUserId) || Room != Inner->AuthorizedRoom)
					{
						if (Inner && Generation == Inner->AuthGeneration)
						{
							Inner->bRequestInFlight = false;
						}
						return; // stale: never deliver a token after disconnect, travel or re-authorisation
					}
					Inner->bRequestInFlight = false;
					if (!bSuccess)
					{
						Inner->ServerReply(false, true);
						return;
					}
					// Same JSON EIK's JoinEOSRoom/JoinChannel expects (FEVIKChannelCredentials).
					FString RoomData;
					const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&RoomData);
					Writer->WriteObjectStart();
					Writer->WriteValue(TEXT("override_userid"), VerifiedProductUserId);
					Writer->WriteValue(TEXT("client_base_url"), ClientBaseUrl);
					Writer->WriteValue(TEXT("participant_token"), ParticipantToken);
					Writer->WriteObjectEnd();
					Writer->Close();
					// Owning-client RPC: sent only on this player's connection (see Docs/Credentials.md on transport).
					Inner->ServerReply(true, false, Room, RoomData);
				});
		});
}

// ---------------------------------------------------------------------------------------------------------------------
// Owning client
// ---------------------------------------------------------------------------------------------------------------------

FString UZeroPay_VoiceAuthComponent::GetLocalVoiceUserId()
{
	const EOS_HConnect Connect = ZeroPayVoiceAuth::GetConnectHandle();
	if (!Connect || EOS_Connect_GetLoggedInUsersCount(Connect) < 1)
	{
		return FString();
	}
	return ZeroPayVoiceAuth::ProductUserIdToString(EOS_Connect_GetLoggedInUserByIndex(Connect, 0));
}

void UZeroPay_VoiceAuthComponent::RequestVoiceRoomCredentials(const FZeroPayVoiceCredentialsDelegate& OnResult)
{
	PendingResult = OnResult;
	RetryCount = 0;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RetryTimer);
	}
	ClientSendRequest();
}

void UZeroPay_VoiceAuthComponent::ClientSendRequest()
{
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	const UWorld* World = GetWorld();
	// Voice needs a dedicated server: a listen-server host or standalone game has no trusted token issuer.
	if (!PC || !PC->IsLocalController() || !World || World->GetNetMode() != NM_Client)
	{
		UE_LOG(LogZeroPayVoice, Log, TEXT("Voice unavailable: not connected to a dedicated server."));
		PendingResult.ExecuteIfBound(false, FString());
		return;
	}

	const double Now = FPlatformTime::Seconds();
	if (Now - LastClientRequestTime < ZeroPayVoiceAuth::ClientMinIntervalSeconds)
	{
		ClientScheduleRetry();
		return;
	}

	const EOS_HConnect Connect = ZeroPayVoiceAuth::GetConnectHandle();
	const EOS_ProductUserId LocalUser = Connect && EOS_Connect_GetLoggedInUsersCount(Connect) > 0 ? EOS_Connect_GetLoggedInUserByIndex(Connect, 0) : nullptr;
	EOS_Connect_IdToken* IdToken = nullptr;
	if (LocalUser)
	{
		EOS_Connect_CopyIdTokenOptions Options = {};
		Options.ApiVersion = EOS_CONNECT_COPYIDTOKEN_API_LATEST;
		Options.LocalUserId = LocalUser;
		if (EOS_Connect_CopyIdToken(Connect, &Options, &IdToken) != EOS_EResult::EOS_Success)
		{
			IdToken = nullptr;
		}
	}
	if (!IdToken || !IdToken->JsonWebToken)
	{
		if (IdToken)
		{
			EOS_Connect_IdToken_Release(IdToken);
		}
		UE_LOG(LogZeroPayVoice, Log, TEXT("Voice unavailable: no EOS Connect login on this client."));
		ClientScheduleRetry();
		return;
	}
	const FString Jwt(UTF8_TO_TCHAR(IdToken->JsonWebToken));
	EOS_Connect_IdToken_Release(IdToken);

	LastClientRequestTime = Now;
	ServerRequestVoiceCredentials(Jwt);
}

void UZeroPay_VoiceAuthComponent::ClientScheduleRetry()
{
	UWorld* World = GetWorld();
	if (!World || !PendingResult.IsBound())
	{
		return;
	}
	if (RetryCount >= ZeroPayVoiceAuth::ClientMaxRetries)
	{
		RetryCount = 0;
		PendingResult.ExecuteIfBound(false, FString());
		return;
	}
	const float Delay = FMath::Min(30.f, 2.f * FMath::Pow(2.f, static_cast<float>(RetryCount)));
	++RetryCount;
	World->GetTimerManager().SetTimer(RetryTimer, FTimerDelegate::CreateUObject(this, &UZeroPay_VoiceAuthComponent::ClientSendRequest), Delay, false);
}

void UZeroPay_VoiceAuthComponent::ClientVoiceCredentials_Implementation(bool bSuccess, bool bRetryable, const FString& RoomName, const FString& RoomData)
{
	if (bSuccess)
	{
		RetryCount = 0;
		JoinedRoom = RoomName;
		PendingResult.ExecuteIfBound(true, RoomData);
		return;
	}
	if (bRetryable)
	{
		ClientScheduleRetry();
		return;
	}
	PendingResult.ExecuteIfBound(false, FString());
}

void UZeroPay_VoiceAuthComponent::OnVoiceChannelExited(const FString& ChannelName, const FVoiceChatResult& Reason)
{
	// A deliberate leave (DisconnectVoice / LeaveEOSRoom) reports success; only an unexpected drop rejoins with a new
	// token. Participant tokens are single-use join credentials, so every rejoin asks the server again.
	if (Reason.IsSuccess() || JoinedRoom.IsEmpty() || ChannelName != JoinedRoom || !PendingResult.IsBound())
	{
		return;
	}
	JoinedRoom.Reset();
	RetryCount = 0;
	ClientScheduleRetry();
}
