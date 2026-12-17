// (c) Ginger Ninja Games Ltd
//
// Per-player voice authorisation, added to BP_ZP_PlayerController_r1.
//
// Server (dedicated server only):
//   AuthorizeVoiceChannel(Label) - called by server game logic; fixes the ONE room this player may join. Membership
//     belongs to the player's connection and authorised room, not to the pawn: calling it again for the same room
//     (e.g. on every respawn) keeps the existing authorisation and returns false while the player already holds
//     credentials for it, so the client does not leave, rejoin or request new credentials.
//   ServerRequestVoiceCredentials - the owning client asks for credentials, sending only its EOS Connect ID token.
//     The server verifies the token (EOS SDK), binds it to this connection's player, rate-limits, mints a participant
//     token for the authorised room (UZeroPay_VoiceTokenService) and returns it to the owning client only.
// Client:
//   RequestVoiceRoomCredentials(Delegate) - replaces the old client-side EVIK "Get EOS Voice Room Token" call. The
//     delegate receives (bWasSuccess, RoomData) exactly like the old one, so the existing join graph is unchanged.
//   Rejoins automatically (new token) if EOS drops the room.
//
// Listen servers and standalone games never authorise voice: voice is simply unavailable there.
// Nothing here logs tokens, ID tokens or credentials.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ZeroPay_VoiceAuthComponent.generated.h"

class UNetConnection;
struct FVoiceChatResult;

DECLARE_DYNAMIC_DELEGATE_TwoParams(FZeroPayVoiceCredentialsDelegate, bool, bWasSuccess, FString, RoomData);

UCLASS(ClassGroup = (ZeroPay), meta = (BlueprintSpawnableComponent), DisplayName = "ZeroPay Voice Auth")
class ZEROPAYMOD_API UZeroPay_VoiceAuthComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UZeroPay_VoiceAuthComponent();

	/**
	 * SERVER: authorises the owning player for the voice channel chosen by server game logic.
	 * Returns true when the owning client should (re)connect to OutRoomName now: on the first authorisation, when the
	 * room changes, or when the player has no valid credentials and no request is pending (throttled). Returns false
	 * when voice is unavailable (not a dedicated server, local/listen-server player, no server credentials) or when the
	 * player is already in, or joining, this room - e.g. on a respawn.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "ZeroPay|Voice")
	bool AuthorizeVoiceChannel(const FString& ChannelLabel, FString& OutRoomName);

	/** SERVER: withdraws voice authorisation (pending requests are discarded). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "ZeroPay|Voice")
	void RevokeVoiceAuthorization();

	/**
	 * OWNING CLIENT: asks the dedicated server for this player's room credentials. OnResult receives
	 * (true, RoomData) for EVIK "Join EOS Voice Room", or (false, "") when voice is unavailable.
	 */
	UFUNCTION(BlueprintCallable, Category = "ZeroPay|Voice")
	void RequestVoiceRoomCredentials(const FZeroPayVoiceCredentialsDelegate& OnResult);

	/** OWNING CLIENT: this player's EOS Product User ID (the voice login name), or "" if not logged in to EOS. */
	UFUNCTION(BlueprintPure, Category = "ZeroPay|Voice")
	static FString GetLocalVoiceUserId();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION(Server, Reliable)
	void ServerRequestVoiceCredentials(const FString& IdToken);

	UFUNCTION(Client, Reliable)
	void ClientVoiceCredentials(bool bSuccess, bool bRetryable, const FString& RoomName, const FString& RoomData);

private:
	// --- Server ---
	void ServerReply(bool bSuccess, bool bRetryable, const FString& RoomName = FString(), const FString& RoomData = FString());
	bool ServerPassesRateLimit();
	bool ServerIsRequestStillValid(int32 Generation, const TWeakObjectPtr<UNetConnection>& Connection, const FString& ProductUserId) const;
	static FString GetPlayerProductUserId(const APlayerController* PC);
	static FString GetPublicClientIp(const UNetConnection* Connection);

	FString AuthorizedRoom;
	int32 AuthGeneration = 0;
	bool bRequestInFlight = false;
	bool bCredentialsDelivered = false;   // the owning client holds credentials for AuthorizedRoom
	double LastConnectPromptTime = -1000.0;
	TArray<double> RecentRequestTimes;

	// --- Owning client ---
	void ClientSendRequest();
	void ClientScheduleRetry();
	void OnVoiceChannelExited(const FString& ChannelName, const FVoiceChatResult& Reason);

	FZeroPayVoiceCredentialsDelegate PendingResult;
	FString JoinedRoom;
	int32 RetryCount = 0;
	double LastClientRequestTime = -1000.0;
	FTimerHandle RetryTimer;
	FDelegateHandle ChannelExitedHandle;
};
