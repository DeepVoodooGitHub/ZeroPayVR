// (c) Ginger Ninja Games Ltd
//
// Dedicated-server-only EOS voice room token service (Docs/Credentials.md, "Voice").
//
// The privileged EOS Web API calls (client_credentials app login + RTC room token creation) run ONLY in a dedicated
// server process, with the trusted-server artifact that EIK resolves on a dedicated server (DedicatedServerArtifactName,
// Config/DedicatedServerEngine.ini). The subsystem is not created in clients, listen servers or standalone games
// (ShouldCreateSubsystem), so player builds have no code path that mints tokens, and player packages carry no
// credential that could.
//
// Nothing in this file logs a token, a credential, an HTTP body or an Authorization header.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Interfaces/IHttpRequest.h"
#include "ZeroPay_VoiceTokenService.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogZeroPayVoice, Log, All);

/** Result of verifying a player's EOS Connect ID token. VerifiedProductUserId is empty on failure. */
using FZeroPayVoiceVerifyCallback = TFunction<void(bool /*bVerified*/, const FString& /*VerifiedProductUserId*/)>;

/** Result of creating a room token. Token is never logged; the caller hands it only to the owning client. */
using FZeroPayVoiceTokenCallback = TFunction<void(bool /*bSuccess*/, const FString& /*ClientBaseUrl*/, const FString& /*ParticipantToken*/)>;

UCLASS()
class ZEROPAYMOD_API UZeroPay_VoiceTokenService : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	/** Exists only in a dedicated server process. */
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** The service for this world, or null when the process is not a dedicated server. */
	static UZeroPay_VoiceTokenService* Get(const UObject* WorldContextObject);

	/**
	 * EOS room name for a channel label chosen by server game logic: "<label>-<server instance id>".
	 * The instance id is random per server process, so servers in the same deployment never share a room and the room
	 * name cannot be guessed. Stable for the life of the process (map travel keeps the room).
	 */
	FString MakeRoomName(const FString& ChannelLabel) const;

	/** Verifies a client's EOS Connect ID token (JWT) for the claimed Product User ID with the EOS SDK. */
	void VerifyIdToken(const FString& ClaimedProductUserId, const FString& IdTokenJwt, FZeroPayVoiceVerifyCallback&& Callback);

	/** Creates a participant token for one verified player in one room via the EOS Voice Web API. */
	void CreateRoomToken(const FString& RoomName, const FString& ProductUserId, const FString& ClientIp, FZeroPayVoiceTokenCallback&& Callback);

private:
	struct FPendingRoomRequest
	{
		FString RoomName;
		FString ProductUserId;
		FString ClientIp;
		FZeroPayVoiceTokenCallback Callback;
		bool bRetriedAfterUnauthorized = false;
	};

	bool LoadServerCredentials();
	void RequestAccessToken();
	void OnAccessTokenResponse(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bConnected);
	void FlushPending(bool bHaveToken);
	void SendRoomRequest(FPendingRoomRequest&& Pending);
	bool HasValidAccessToken() const;

	FString ServerInstanceId;

	// Trusted-server credentials, read from EIK settings in this process only. Never logged.
	FString ClientId;
	FString ClientSecret;
	FString DeploymentId;
	FString ProductId;
	FString SandboxId;
	bool bCredentialsLoaded = false;

	FString AccessToken;
	double AccessTokenExpiresAt = 0.0;
	bool bAccessTokenRequestInFlight = false;
	TArray<FPendingRoomRequest> PendingRoomRequests;

	/** Guards callbacks from EOS/HTTP that may arrive after this subsystem is torn down. */
	TSharedPtr<bool> AliveToken;
};
