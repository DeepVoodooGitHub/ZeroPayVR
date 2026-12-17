// (c) Ginger Ninja Games Ltd

#include "Voice/ZeroPay_VoiceTokenService.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HttpModule.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/Base64.h"
#include "Misc/Guid.h"
#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "OnlineSubsystem.h"
#include "IOnlineSubsystemEOS.h"
#include "IEOSSDKManager.h"
#include "EIKSettings.h"
#include "eos_sdk.h"
#include "eos_connect.h"

DEFINE_LOG_CATEGORY(LogZeroPayVoice);

namespace ZeroPayVoice
{
	static const TCHAR* AuthUrl = TEXT("https://api.epicgames.dev/auth/v1/oauth/token");
	#define ZEROPAY_VOICE_ROOM_URL_FORMAT TEXT("https://api.epicgames.dev/rtc/v1/%s/room/%s")
	static constexpr float HttpTimeoutSeconds = 15.f;
	static constexpr double AccessTokenSafetyMarginSeconds = 120.0;
	static constexpr int32 MaxPendingRoomRequests = 64;

	/** Room/label characters kept: EOS room names are case-sensitive; keep a conservative URL-safe set. */
	static FString SanitiseLabel(const FString& In)
	{
		FString Out;
		Out.Reserve(In.Len());
		for (const TCHAR C : In)
		{
			if (FChar::IsAlnum(C) || C == TEXT('_') || C == TEXT('-'))
			{
				Out.AppendChar(C);
			}
			if (Out.Len() >= 32)
			{
				break;
			}
		}
		return Out.IsEmpty() ? FString(TEXT("Voice")) : Out;
	}

	static bool IsHexOrDash(const FString& In)
	{
		for (const TCHAR C : In)
		{
			if (!FChar::IsHexDigit(C) && C != TEXT('-'))
			{
				return false;
			}
		}
		return !In.IsEmpty();
	}

	static EOS_HConnect GetServerConnectHandle()
	{
		IOnlineSubsystem* OSS = IOnlineSubsystem::Get(TEXT("EIK"));
		if (!OSS)
		{
			return nullptr;
		}
		IOnlineSubsystemEOS* EOS = static_cast<IOnlineSubsystemEOS*>(OSS);
		const IEIKPlatformHandlePtr Platform = EOS->GetEOSPlatformHandle();
		if (!Platform.IsValid() || !static_cast<EOS_HPlatform>(*Platform))
		{
			return nullptr;
		}
		return EOS_Platform_GetConnectInterface(*Platform);
	}

	/** Heap context for one EOS_Connect_VerifyIdToken call. */
	struct FVerifyContext
	{
		TWeakPtr<bool> Alive;
		FString ClaimedProductUserId;
		FString ExpectedProductId;
		FString ExpectedSandboxId;
		FString ExpectedDeploymentId;
		FZeroPayVoiceVerifyCallback Callback;
	};

	static FString AnsiOrEmpty(const char* Value)
	{
		return Value ? FString(UTF8_TO_TCHAR(Value)) : FString();
	}

	static void EOS_CALL OnVerifyIdToken(const EOS_Connect_VerifyIdTokenCallbackInfo* Data)
	{
		if (!Data || !Data->ClientData)
		{
			return;
		}
		FVerifyContext* Context = static_cast<FVerifyContext*>(Data->ClientData);

		// Copy everything out of the SDK-owned struct now; it is invalid after this callback returns.
		bool bVerified = Data->ResultCode == EOS_EResult::EOS_Success && Data->ProductUserId != nullptr;
		FString VerifiedProductUserId;
		if (bVerified)
		{
			char Buffer[EOS_PRODUCTUSERID_MAX_LENGTH + 1] = {};
			int32_t BufferLength = sizeof(Buffer);
			bVerified = EOS_ProductUserId_ToString(Data->ProductUserId, Buffer, &BufferLength) == EOS_EResult::EOS_Success;
			VerifiedProductUserId = bVerified ? FString(UTF8_TO_TCHAR(Buffer)) : FString();
		}
		// The token must be for the claimed player and for this product, sandbox and deployment.
		if (bVerified && !VerifiedProductUserId.Equals(Context->ClaimedProductUserId, ESearchCase::IgnoreCase))
		{
			bVerified = false;
		}
		const FString TokenProduct = AnsiOrEmpty(Data->ProductId);
		const FString TokenSandbox = AnsiOrEmpty(Data->SandboxId);
		const FString TokenDeployment = AnsiOrEmpty(Data->DeploymentId);
		if (bVerified && ((!TokenProduct.IsEmpty() && !TokenProduct.Equals(Context->ExpectedProductId, ESearchCase::IgnoreCase)) ||
			(!TokenSandbox.IsEmpty() && !TokenSandbox.Equals(Context->ExpectedSandboxId, ESearchCase::IgnoreCase)) ||
			(!TokenDeployment.IsEmpty() && !TokenDeployment.Equals(Context->ExpectedDeploymentId, ESearchCase::IgnoreCase))))
		{
			bVerified = false;
		}
		if (!bVerified)
		{
			// Result code only (no token, no claims).
			UE_LOG(LogZeroPayVoice, Warning, TEXT("EOS ID token verification failed (%s)."), UTF8_TO_TCHAR(EOS_EResult_ToString(Data->ResultCode)));
			VerifiedProductUserId.Reset();
		}

		auto Finish = [Context, bVerified, VerifiedProductUserId]()
		{
			if (Context->Alive.IsValid() && Context->Callback)
			{
				Context->Callback(bVerified, VerifiedProductUserId);
			}
			delete Context;
		};
		if (IsInGameThread())
		{
			Finish();
		}
		else
		{
			AsyncTask(ENamedThreads::GameThread, MoveTemp(Finish));
		}
	}
}

bool UZeroPay_VoiceTokenService::ShouldCreateSubsystem(UObject* Outer) const
{
	// Trusted logic only: never in clients, listen servers, standalone games or the editor's own world.
	return IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

void UZeroPay_VoiceTokenService::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	AliveToken = MakeShared<bool>(true);
	ServerInstanceId = FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
	bCredentialsLoaded = LoadServerCredentials();
	UE_LOG(LogZeroPayVoice, Log, TEXT("Voice token service started (dedicated server). Server credentials %s."),
		bCredentialsLoaded ? TEXT("available") : TEXT("MISSING - voice disabled"));
}

void UZeroPay_VoiceTokenService::Deinitialize()
{
	AliveToken.Reset();
	for (FPendingRoomRequest& Pending : PendingRoomRequests)
	{
		if (Pending.Callback)
		{
			Pending.Callback(false, FString(), FString());
		}
	}
	PendingRoomRequests.Reset();
	AccessToken.Reset();
	ClientSecret.Reset();
	Super::Deinitialize();
}

UZeroPay_VoiceTokenService* UZeroPay_VoiceTokenService::Get(const UObject* WorldContextObject)
{
	if (!IsRunningDedicatedServer() || !WorldContextObject)
	{
		return nullptr;
	}
	const UWorld* World = WorldContextObject->GetWorld();
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<UZeroPay_VoiceTokenService>() : nullptr;
}

bool UZeroPay_VoiceTokenService::LoadServerCredentials()
{
	// On a dedicated server EIK resolves every artifact lookup to DedicatedServerArtifactName (EIKSettings.cpp), whose
	// secret lives only in the git-ignored Config/DedicatedServerEngine.ini that is staged into server packages only.
	const UEIKSettings* Settings = GetDefault<UEIKSettings>();
	if (!Settings || Settings->DedicatedServerArtifactName.IsEmpty())
	{
		UE_LOG(LogZeroPayVoice, Error, TEXT("No DedicatedServerArtifactName configured; voice tokens unavailable."));
		return false;
	}
	FEOSArtifactSettings Artifact;
	if (!UEIKSettings::GetSettingsForArtifact(Settings->DedicatedServerArtifactName, Artifact))
	{
		UE_LOG(LogZeroPayVoice, Error, TEXT("Server artifact not found; voice tokens unavailable (see Docs/Credentials.md)."));
		return false;
	}
	ClientId = Artifact.ClientId;
	ClientSecret = Artifact.ClientSecret;
	DeploymentId = Artifact.DeploymentId;
	ProductId = Artifact.ProductId;
	SandboxId = Artifact.SandboxId;
	if (ClientId.IsEmpty() || ClientSecret.IsEmpty() || !ZeroPayVoice::IsHexOrDash(DeploymentId))
	{
		UE_LOG(LogZeroPayVoice, Error, TEXT("Server artifact is incomplete; voice tokens unavailable (see Docs/Credentials.md)."));
		ClientSecret.Reset();
		return false;
	}
	return true;
}

FString UZeroPay_VoiceTokenService::MakeRoomName(const FString& ChannelLabel) const
{
	return FString::Printf(TEXT("%s-%s"), *ZeroPayVoice::SanitiseLabel(ChannelLabel), *ServerInstanceId);
}

void UZeroPay_VoiceTokenService::VerifyIdToken(const FString& ClaimedProductUserId, const FString& IdTokenJwt, FZeroPayVoiceVerifyCallback&& Callback)
{
	const EOS_HConnect Connect = ZeroPayVoice::GetServerConnectHandle();
	const EOS_ProductUserId Claimed = EOS_ProductUserId_FromString(TCHAR_TO_UTF8(*ClaimedProductUserId));
	if (!Connect || !Claimed || EOS_ProductUserId_IsValid(Claimed) != EOS_TRUE || IdTokenJwt.IsEmpty())
	{
		Callback(false, FString());
		return;
	}

	ZeroPayVoice::FVerifyContext* Context = new ZeroPayVoice::FVerifyContext();
	Context->Alive = AliveToken;
	Context->ClaimedProductUserId = ClaimedProductUserId;
	Context->ExpectedProductId = ProductId;
	Context->ExpectedSandboxId = SandboxId;
	Context->ExpectedDeploymentId = DeploymentId;
	Context->Callback = MoveTemp(Callback);

	const FTCHARToUTF8 JwtUtf8(*IdTokenJwt);
	EOS_Connect_IdToken IdToken = {};
	IdToken.ApiVersion = EOS_CONNECT_IDTOKEN_API_LATEST;
	IdToken.ProductUserId = Claimed;
	IdToken.JsonWebToken = JwtUtf8.Get();

	EOS_Connect_VerifyIdTokenOptions Options = {};
	Options.ApiVersion = EOS_CONNECT_VERIFYIDTOKEN_API_LATEST;
	Options.IdToken = &IdToken;
	// The SDK copies the options before returning.
	EOS_Connect_VerifyIdToken(Connect, &Options, Context, &ZeroPayVoice::OnVerifyIdToken);
}

bool UZeroPay_VoiceTokenService::HasValidAccessToken() const
{
	return !AccessToken.IsEmpty() && FPlatformTime::Seconds() < AccessTokenExpiresAt;
}

void UZeroPay_VoiceTokenService::CreateRoomToken(const FString& RoomName, const FString& ProductUserId, const FString& ClientIp, FZeroPayVoiceTokenCallback&& Callback)
{
	if (!bCredentialsLoaded || RoomName.IsEmpty() || ProductUserId.IsEmpty() || PendingRoomRequests.Num() >= ZeroPayVoice::MaxPendingRoomRequests)
	{
		Callback(false, FString(), FString());
		return;
	}
	FPendingRoomRequest Pending;
	Pending.RoomName = RoomName;
	Pending.ProductUserId = ProductUserId;
	Pending.ClientIp = ClientIp;
	Pending.Callback = MoveTemp(Callback);

	if (HasValidAccessToken())
	{
		SendRoomRequest(MoveTemp(Pending));
		return;
	}
	PendingRoomRequests.Add(MoveTemp(Pending));
	RequestAccessToken();
}

void UZeroPay_VoiceTokenService::RequestAccessToken()
{
	if (bAccessTokenRequestInFlight)
	{
		return;
	}
	bAccessTokenRequestInFlight = true;

	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(ZeroPayVoice::AuthUrl);
	Request->SetVerb(TEXT("POST"));
	Request->SetTimeout(ZeroPayVoice::HttpTimeoutSeconds);
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/x-www-form-urlencoded"));
	Request->SetHeader(TEXT("Accept"), TEXT("application/json"));
	Request->SetHeader(TEXT("Authorization"), TEXT("Basic ") + FBase64::Encode(ClientId + TEXT(":") + ClientSecret));
	Request->SetContentAsString(FString::Printf(TEXT("grant_type=client_credentials&deployment_id=%s"), *DeploymentId));

	TWeakPtr<bool> Alive = AliveToken;
	TWeakObjectPtr<UZeroPay_VoiceTokenService> WeakThis(this);
	Request->OnProcessRequestComplete().BindLambda([Alive, WeakThis](FHttpRequestPtr Req, FHttpResponsePtr Resp, bool bConnected)
	{
		if (Alive.IsValid() && WeakThis.IsValid())
		{
			WeakThis->OnAccessTokenResponse(Req, Resp, bConnected);
		}
	});
	Request->ProcessRequest();
}

void UZeroPay_VoiceTokenService::OnAccessTokenResponse(FHttpRequestPtr /*Request*/, FHttpResponsePtr Response, bool bConnected)
{
	bAccessTokenRequestInFlight = false;
	AccessToken.Reset();
	AccessTokenExpiresAt = 0.0;

	const int32 Code = Response.IsValid() ? Response->GetResponseCode() : 0;
	TSharedPtr<FJsonObject> Json;
	if (bConnected && Code == 200 &&
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), Json) && Json.IsValid())
	{
		FString Token;
		double ExpiresIn = 0.0;
		if (Json->TryGetStringField(TEXT("access_token"), Token) && !Token.IsEmpty())
		{
			Json->TryGetNumberField(TEXT("expires_in"), ExpiresIn);
			AccessToken = MoveTemp(Token);
			AccessTokenExpiresAt = FPlatformTime::Seconds() + FMath::Max(60.0, ExpiresIn - ZeroPayVoice::AccessTokenSafetyMarginSeconds);
		}
	}
	if (AccessToken.IsEmpty())
	{
		// Status code only: the body can contain credentials or tokens.
		UE_LOG(LogZeroPayVoice, Error, TEXT("EOS app authentication for voice failed (HTTP %d). Check the server client and its policy (Docs/Credentials.md)."), Code);
	}
	FlushPending(!AccessToken.IsEmpty());
}

void UZeroPay_VoiceTokenService::FlushPending(bool bHaveToken)
{
	TArray<FPendingRoomRequest> Pending = MoveTemp(PendingRoomRequests);
	PendingRoomRequests.Reset();
	for (FPendingRoomRequest& Item : Pending)
	{
		if (bHaveToken)
		{
			SendRoomRequest(MoveTemp(Item));
		}
		else if (Item.Callback)
		{
			Item.Callback(false, FString(), FString());
		}
	}
}

void UZeroPay_VoiceTokenService::SendRoomRequest(FPendingRoomRequest&& Pending)
{
	FString Body;
	{
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Body);
		Writer->WriteObjectStart();
		Writer->WriteArrayStart(TEXT("participants"));
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("puid"), Pending.ProductUserId);
		if (!Pending.ClientIp.IsEmpty())
		{
			Writer->WriteValue(TEXT("clientIp"), Pending.ClientIp);
		}
		Writer->WriteValue(TEXT("hardMuted"), false);
		Writer->WriteObjectEnd();
		Writer->WriteArrayEnd();
		Writer->WriteObjectEnd();
		Writer->Close();
	}

	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(FString::Printf(ZEROPAY_VOICE_ROOM_URL_FORMAT, *DeploymentId, *Pending.RoomName));
	Request->SetVerb(TEXT("POST"));
	Request->SetTimeout(ZeroPayVoice::HttpTimeoutSeconds);
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	Request->SetHeader(TEXT("Accept"), TEXT("application/json"));
	Request->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + AccessToken);
	Request->SetContentAsString(Body);

	TWeakPtr<bool> Alive = AliveToken;
	TWeakObjectPtr<UZeroPay_VoiceTokenService> WeakThis(this);
	TSharedRef<FPendingRoomRequest> Shared = MakeShared<FPendingRoomRequest>(MoveTemp(Pending));
	Request->OnProcessRequestComplete().BindLambda([Alive, WeakThis, Shared](FHttpRequestPtr, FHttpResponsePtr Resp, bool bConnected)
	{
		if (!Alive.IsValid() || !WeakThis.IsValid())
		{
			return;
		}
		UZeroPay_VoiceTokenService* Self = WeakThis.Get();
		const int32 Code = Resp.IsValid() ? Resp->GetResponseCode() : 0;

		if (Code == 401 && !Shared->bRetriedAfterUnauthorized)
		{
			// Cached app token expired or revoked early: refresh once.
			Shared->bRetriedAfterUnauthorized = true;
			Self->AccessToken.Reset();
			Self->AccessTokenExpiresAt = 0.0;
			Self->PendingRoomRequests.Add(MoveTemp(*Shared));
			Self->RequestAccessToken();
			return;
		}

		FString ClientBaseUrl;
		FString ParticipantToken;
		TSharedPtr<FJsonObject> Json;
		if (bConnected && Code >= 200 && Code < 300 &&
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Resp->GetContentAsString()), Json) && Json.IsValid())
		{
			Json->TryGetStringField(TEXT("clientBaseUrl"), ClientBaseUrl);
			const TArray<TSharedPtr<FJsonValue>>* Participants = nullptr;
			if (Json->TryGetArrayField(TEXT("participants"), Participants) && Participants)
			{
				for (const TSharedPtr<FJsonValue>& Value : *Participants)
				{
					const TSharedPtr<FJsonObject>* Participant = nullptr;
					FString Puid;
					if (Value.IsValid() && Value->TryGetObject(Participant) && Participant && (*Participant)->TryGetStringField(TEXT("puid"), Puid) &&
						Puid.Equals(Shared->ProductUserId, ESearchCase::IgnoreCase))
					{
						(*Participant)->TryGetStringField(TEXT("token"), ParticipantToken);
						break;
					}
				}
			}
		}
		const bool bSuccess = !ClientBaseUrl.IsEmpty() && !ParticipantToken.IsEmpty();
		if (!bSuccess)
		{
			UE_LOG(LogZeroPayVoice, Warning, TEXT("EOS voice room token request failed (HTTP %d)."), Code);
		}
		if (Shared->Callback)
		{
			Shared->Callback(bSuccess, ClientBaseUrl, ParticipantToken);
		}
	});
	Request->ProcessRequest();
}
