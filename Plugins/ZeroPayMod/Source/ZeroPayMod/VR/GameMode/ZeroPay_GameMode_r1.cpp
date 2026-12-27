// (c) Ginger Ninja Games Ltd

#include "VR/GameMode/ZeroPay_GameMode_r1.h"
#include "ZeroPayMod.h"
#include "GameMapsSettings.h"
#include "Misc/PackageName.h"
#include "ModSupport/ZeroPay_ModLifecycle.h"


void AZeroPay_GameMode_r1::PostInitializeComponents()
{
    Super::PostInitializeComponents();

    PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(
        this, &AZeroPay_GameMode_r1::HandlePostLoadMap);
}

void AZeroPay_GameMode_r1::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadMapHandle);
    PostLoadMapHandle.Reset();

    Super::EndPlay(EndPlayReason);
}

void AZeroPay_GameMode_r1::HandlePostLoadMap(UWorld* LoadedWorld)
{
    // Ignore broadcasts for other worlds (PIE instances, transition map).
    if (LoadedWorld != GetWorld())
    {
        return;
    }

    OnPostLoadMap();
}

void AZeroPay_GameMode_r1::InitGameState()
{
    // Default C++ behaviour: Super + config + (optional) logging
    Super::InitGameState();

    // Drive everything through the BP-native version, don't care about error (mod's can't error)
    ZeroPayInitGameMode();
}

void AZeroPay_GameMode_r1::StartPlay()
{
    Super::StartPlay();

    ZeroPayStartPlay();
}

void AZeroPay_GameMode_r1::HandleSeamlessTravelPlayer(AController*& C)
{
    // Base wires PlayerState and some session bits.
    Super::HandleSeamlessTravelPlayer(C);

    APlayerController* OldPC = Cast<APlayerController>(C);
    if (!OldPC) return;

    /* Look at desired class; if we can't use the current GM's (i.e. bad or set to none) use the previous.. should be ZeroPayVR BP one.. */
    UClass* DesiredPCClass = PlayerControllerClass ? PlayerControllerClass.Get() : OldPC->GetClass() ;

    /* If already correct class, you're done. */
    if (OldPC->IsA(DesiredPCClass))
    {
        RestartPlayer(OldPC);
        return;
    }

    // Spawn the correct controller class in the NEW world
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Params.ObjectFlags |= RF_Transient; // controllers are transient by default
    APlayerController* NewPC = GetWorld()->SpawnActor<APlayerController>(DesiredPCClass, Params);
    if (!NewPC) return;

    // Preserve network connection + ownership without disconnecting the client
    SwapPlayerControllers(OldPC, NewPC);

    // Hand the engine back the new controller pointer
    C = NewPC;

    // Keep/transfer PlayerState (Super() should have set this up; keep it explicit)
    NewPC->PlayerState = OldPC->PlayerState;

    // Spawn/possess the correct pawn for this map
    RestartPlayer(NewPC);

    // Clean up the old controller
    OldPC->Destroy();
}

bool AZeroPay_GameMode_r1::RequestLevelEnd(EZeroPayLevelEndReason Reason)
{
    // Server-authoritative: only the authority's game mode decides (game modes only exist there anyway)
    if (!HasAuthority())
    {
        return false;
    }

    if (LevelEndState != EZeroPayLevelEndState::Running)
    {
        UE_LOG(LogZeroPay, Verbose, TEXT("[LevelEnd] RequestLevelEnd(%s) ignored: an end was already requested (%s)"),
            *UEnum::GetValueAsString(Reason), *UEnum::GetValueAsString(LevelEndReason));
        return false;
    }

    LevelEndState = EZeroPayLevelEndState::EndRequested;
    LevelEndReason = Reason;

    UE_LOG(LogZeroPay, Log, TEXT("[LevelEnd] Level end requested (%s) on %s"),
        *UEnum::GetValueAsString(Reason), *GetNameSafe(GetWorld()));

    OnLevelEndRequested.Broadcast(Reason);

    // One request -> one decision (repeats were rejected above)
    HandleLevelEndRequested(Reason);
    return true;
}

void AZeroPay_GameMode_r1::HandleLevelEndRequested_Implementation(EZeroPayLevelEndReason Reason)
{
    // Requesting is not completing: without a Blueprint implementation nothing moves the server on.
    UE_LOG(LogZeroPay, Warning, TEXT("[LevelEnd] No level-end handler implemented: the server stays on this level"));
}

FString AZeroPay_GameMode_r1::GetServerLobbyMapName()
{
    return FPackageName::GetShortName(UGameMapsSettings::GetGameDefaultMap(EDefaultMapRequestType::Server));
}

bool AZeroPay_GameMode_r1::IsServerLobbyLevel() const
{
    // ZeroPay (2026-12-27): this session's lobby - the active custom lobby, or the standard lobby
    return UZeroPay_ModLifecycleLibrary::IsSessionLobbyWorld(GetWorld());
}

bool AZeroPay_GameMode_r1::BeginLevelEndTransition()
{
    if (LevelEndState != EZeroPayLevelEndState::EndRequested)
    {
        UE_LOG(LogZeroPay, Warning, TEXT("[LevelEnd] BeginLevelEndTransition ignored: state is %s"),
            *UEnum::GetValueAsString(LevelEndState));
        return false;
    }

    LevelEndState = EZeroPayLevelEndState::Completing;
    UE_LOG(LogZeroPay, Log, TEXT("[LevelEnd] Level end transition started (%s)"), *UEnum::GetValueAsString(LevelEndReason));
    return true;
}

void AZeroPay_GameMode_r1::NotifyPlayerDied(AController* Player, APawn* DeadPawn, AController* Killer, AActor* DamageCauser)
{
    if (!Player)
    {
        UE_LOG(LogZeroPay, Warning, TEXT("[PlayerDied] NotifyPlayerDied called with no controller; ignored"));
        return;
    }

    // One death, one notification: ignore repeats for the same pawn (e.g. several hits processed after the death)
    if (DeadPawn)
    {
        const FObjectKey PawnKey(DeadPawn);
        if (const FObjectKey* Last = LastReportedDeadPawn.Find(Player); Last && *Last == PawnKey)
        {
            UE_LOG(LogZeroPay, Verbose, TEXT("[PlayerDied] Repeat death of %s ignored"), *GetNameSafe(DeadPawn));
            return;
        }
        LastReportedDeadPawn.Add(Player, PawnKey);
    }

    // Drop entries for controllers that have gone (disconnects)
    for (auto It = LastReportedDeadPawn.CreateIterator(); It; ++It)
    {
        if (!It.Key().IsValid())
        {
            It.RemoveCurrent();
        }
    }

    // Object names only: player names can be platform account names
    UE_LOG(LogZeroPay, Log, TEXT("[PlayerDied] %s died (pawn %s, killer %s)"),
        *Player->GetName(), *GetNameSafe(DeadPawn), *GetNameSafe(Killer));

    OnPlayerDied.Broadcast(Player, DeadPawn, Killer, DamageCauser);
}
