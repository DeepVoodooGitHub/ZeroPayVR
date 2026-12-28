// (c) Ginger Ninja Games Ltd

#include "VR/ZeroPay_GameInstance_r1.h"
#include "AudioMixerBlueprintLibrary.h"
#include "Kismet/GameplayStatics.h"
#include "GameMapsSettings.h"
#include "Engine/World.h"
#include "Debug/ZeroPay_InternalDebug.h"
#include "UObject/UObjectGlobals.h"
#include "ZeroPayMod.h"
#include "ModSupport/ZeroPay_ModLifecycle.h"
#include "ModSupport/ZeroPay_ModEngine.h"
#include "Pak/ZeroPay_PakEngine.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Engine/NetDriver.h"
#include "TimerManager.h"

void UZeroPay_GameInstance_r1::Init()
{
    Super::Init();

    /* Clear globals (until we find a better solution) */
    InternalStoredLogEntries.Empty();
    InternalDebugTargetActor = nullptr;

    PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UZeroPay_GameInstance_r1::HandlePostLoadMap);

    // ZeroPay (2026-12-27): a dedicated server's lobby comes from its configuration file
    if (IsRunningDedicatedServer())
    {
        ReadServerLobbyConfiguration();
    }

    UE_LOG(LogTemp, Warning, TEXT("ZeroPay GameInstance Init(): %p, World: %s, WorldType: %d - %s"), this, *GetWorld()->GetName(), (int32)GetWorld()->WorldType, *GetWorld()->PersistentLevel->GetName());
}


void UZeroPay_GameInstance_r1::Shutdown()
{
    FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadMapHandle);
    PostLoadMapHandle.Reset();

    // ZeroPay: this game instance no longer owns any mod content (matters in the editor, where PIE game instances
    // come and go in one process; in a packaged game the process ends anyway)
    HandleSessionLeft();

    Super::Shutdown();
}

void UZeroPay_GameInstance_r1::HandlePostLoadMap(UWorld* LoadedWorld)
{
    // Another PIE instance's world.
    if (!LoadedWorld || LoadedWorld->GetGameInstance() != this)
    {
        return;
    }

    // Ignore the brief transition map used by seamless travel.
    const FSoftObjectPath& TransitionMap = UGameMapsSettings::GetGameMapsSettings()->TransitionMap;
    if (!TransitionMap.IsNull() && LoadedWorld->GetMapName().Contains(TransitionMap.GetAssetName()))
    {
        return;
    }

    // ZeroPay (2026-12-27): back in a standalone world (main menu) = the session was left: release its content
    if (LoadedWorld->GetNetMode() == NM_Standalone)
    {
        HandleSessionLeft();
    }

    if (LoadedWorld->GetNetMode() == NM_Client)
    {
        UE_LOG(LogTemp, Log, TEXT("ZeroPay: client map loaded - %s"), *LoadedWorld->GetMapName());

        OnClientMapLoaded.Broadcast(LoadedWorld);
        K2_OnClientMapLoaded(LoadedWorld);
    }
    else
    {
        UE_LOG(LogTemp, Log, TEXT("ZeroPay: server map loaded - %s"), *LoadedWorld->GetMapName());

        OnServerMapLoaded.Broadcast(LoadedWorld);
        K2_OnServerMapLoaded(LoadedWorld);
    }
    
}

/* >>> Selected lobby and session content (ZeroPay, 2026-12-27) <<< */

FString UZeroPay_GameInstance_r1::GetContentOwnerId() const
{
    return FString::Printf(TEXT("%s#%u"), *GetName(), GetUniqueID());
}

void UZeroPay_GameInstance_r1::ReadServerLobbyConfiguration()
{
    // Same file as BP_ZP_GameInstance_r1.LoadJSONConfiguration: -config=<file> or ServerSample.json in the project directory
    FString ConfigName;
    if (!FParse::Value(FCommandLine::Get(), TEXT("config="), ConfigName) || ConfigName.IsEmpty())
    {
        ConfigName = TEXT("ServerSample.json");
    }
    const FString ConfigPath = FPaths::ProjectDir() + ConfigName;

    FString JsonString;
    TSharedPtr<FJsonObject> Json;
    if (!FFileHelper::LoadFileToString(JsonString, *ConfigPath)
        || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(JsonString), Json) || !Json.IsValid())
    {
        UE_LOG(LogZeroPay, Log, TEXT("[Lobby] No readable server configuration; the standard ZeroPay lobby is used"));
        return;
    }

    FString Value;
    double Number = 0.0;
    int64 LobbyModID = 0;
    if (Json->TryGetStringField(TEXT("LobbyModID"), Value))
    {
        Value.TrimStartAndEndInline();
        if (Value.StartsWith(TEXT("UGC")))
        {
            Value.MidInline(3);
        }
        LobbyModID = Value.IsNumeric() ? FCString::Strtoi64(*Value, nullptr, 10) : -1;
    }
    else if (Json->TryGetNumberField(TEXT("LobbyModID"), Number))
    {
        LobbyModID = (int64)Number;
    }

    if (LobbyModID < 0)
    {
        LastLobbyError = TEXT("LobbyModID in the server configuration is not a mod ID");
        UE_LOG(LogZeroPay, Error, TEXT("[Lobby] LobbyModID in the server configuration is not a mod ID; the standard ZeroPay lobby is used"));
        return;
    }

    FString Message;
    UZeroPay_ModLifecycleLibrary::SelectLobby(this, LobbyModID, TEXT("ServerConfiguration"), Message);
}

void UZeroPay_GameInstance_r1::BuildSessionModContent(TArray<FZeroPaySessionModContent>& OutContent, int64& OutLobbyModID) const
{
    OutContent.Reset();
    OutLobbyModID = LobbyState == EZeroPayLobbyState::Active ? SessionLobbyModID : 0;

    UZeroPay_PakEngine* Pak = UZeroPay_PakEngine::Get();
    const TArray<int64> LobbyMods = Pak->GetOwnedMods(UZeroPay_PakEngine::MakeOwnerKey(GetContentOwnerId(), EZeroPayModContentRole::SelectedLobby));
    const TArray<int64> GameMods = Pak->GetOwnedMods(UZeroPay_PakEngine::MakeOwnerKey(GetContentOwnerId(), EZeroPayModContentRole::Gameplay));

    auto Add = [&OutContent, Pak](int64 ModID, bool bLobby)
    {
        FZeroPaySessionModContent& Entry = OutContent.AddDefaulted_GetRef();
        Entry.ModID = ModID;
        Entry.bSelectedLobby = bLobby;
        const UZeroPay_PakEngine::FModContentRecord* Record = Pak->FindContentRecord(ModID);
        Entry.Version = Record ? Record->PinnedVersion : FString();
        Entry.FileID = Record ? Record->PinnedFileID : 0;
        Entry.Platform = UZeroPay_ModEngine::GetPlatform();
    };
    for (const int64 ModID : LobbyMods)
    {
        Add(ModID, true);
    }
    for (const int64 ModID : GameMods)
    {
        if (!LobbyMods.Contains(ModID))
        {
            Add(ModID, false);
        }
    }
    OutContent.Sort([](const FZeroPaySessionModContent& A, const FZeroPaySessionModContent& B) { return A.ModID < B.ModID; });
}

void UZeroPay_GameInstance_r1::HandleSessionModContent(UWorld* World, const TArray<FZeroPaySessionModContent>& Content, int64 LobbyModID)
{
    // Servers and listen hosts own their content directly (one set of claims per game instance)
    if (!World || World->GetNetMode() != NM_Client)
    {
        return;
    }

    SessionLobbyModID = LobbyModID;
    UZeroPay_PakEngine* Pak = UZeroPay_PakEngine::Get();
    const FString LobbyKey = UZeroPay_PakEngine::MakeOwnerKey(GetContentOwnerId(), EZeroPayModContentRole::SelectedLobby);
    const FString GameKey = UZeroPay_PakEngine::MakeOwnerKey(GetContentOwnerId(), EZeroPayModContentRole::Gameplay);

    TSet<int64> LobbySet, GameSet;
    TArray<FString> LobbyProblems, GameProblems, Unverified;
    int32 LobbyVersionProblems = 0;
    for (const FZeroPaySessionModContent& Entry : Content)
    {
        if (Entry.ModID <= 0)
        {
            continue;
        }
        FString LocalVersion;
        TArray<FString>& Problems = Entry.bSelectedLobby ? LobbyProblems : GameProblems;
        const EZeroPayVersionMatch Match = UZeroPay_ModLifecycleLibrary::CompareModVersions(Entry.ModID, Entry.Version, Entry.FileID, Entry.Platform, LocalVersion);
        if (Match == EZeroPayVersionMatch::Different)
        {
            Problems.Add(FString::Printf(TEXT("UGC%lld (server version '%s', yours '%s')"), Entry.ModID, *Entry.Version, *LocalVersion));
            LobbyVersionProblems += Entry.bSelectedLobby ? 1 : 0;
            continue;
        }
        if (Match == EZeroPayVersionMatch::Unverified)
        {
            Unverified.Add(FString::Printf(TEXT("UGC%lld%s (server '%s', yours '%s')"), Entry.ModID, Entry.bSelectedLobby ? TEXT(" [lobby]") : TEXT(""), *Entry.Version, *LocalVersion));
        }

        // Every lobby: locally available content is mounted here (the lobby travel events only show messages)
        if (!Pak->IsModMounted(Entry.ModID))
        {
            FString MountError;
            if (!Pak->MountModContent(Entry.ModID, MountError))
            {
                Problems.Add(FString::Printf(TEXT("UGC%lld (not installed)"), Entry.ModID));
                continue;
            }
        }

        FString ClaimError;
        if (Pak->ClaimModContent(Entry.ModID, Entry.bSelectedLobby ? LobbyKey : GameKey, ClaimError))
        {
            (Entry.bSelectedLobby ? LobbySet : GameSet).Add(Entry.ModID);
        }
    }

    // Content the session no longer uses (previous match, previous lobby) is released; shared content stays
    Pak->ReleaseOwner(LobbyKey, &LobbySet);
    Pak->ReleaseOwner(GameKey, &GameSet);
    ActiveLobbyModIDs = LobbySet.Array();

    // Copies without release versions (uploaded before zp-r1 tags) on another platform than the server's cannot be
    // identified: they are used, as before version tracking, but never silently (once per set of mods)
    const FString UnverifiedReport = FString::Join(Unverified, TEXT(", "));
    if (UnverifiedReport != LastReportedUnverified)
    {
        LastReportedUnverified = UnverifiedReport;
        if (Unverified.Num() > 0)
        {
            const FString Message = FString::Printf(TEXT("Mod versions could not be verified against the server (uploaded without release versions): %s. They are used as they are; if the content differs from the server's, update these mods or ask the author to publish them again."), *UnverifiedReport);
            UE_LOG(LogZeroPay, Warning, TEXT("[Mods] %s"), *Message);
            UZeroPay_InternalDebugFunctionLibrary::PrintInternalString(nullptr, nullptr, Message, FDebugConsoleLevel::Warn);
        }
    }

    if (LobbyProblems.Num() == 0 && GameProblems.Num() == 0)
    {
        LastReportedVersionMismatch.Reset();
        return;
    }

    const FString Report = FString::Join(LobbyProblems.Num() ? LobbyProblems : GameProblems, TEXT(", "));
    if (Report == LastReportedVersionMismatch)
    {
        return; // reported once already
    }
    LastReportedVersionMismatch = Report;

    // 2026-12-28: routing rules in UZeroPay_ModLifecycleLibrary::DecideContentRoute (published transition from a
    // lobby: main menu download and rejoin; a different version of the running lobby, or a mismatch inside a match:
    // disconnect)
    const AZeroPay_GameState_r1* GS = World->GetGameState<AZeroPay_GameState_r1>();
    const bool bTravelPublished = GS && GS->SessionTravel.bActive;
    const bool bEnteringLobby = bTravelPublished && LobbyModID > 0 && GS->SessionTravel.ModIDs.Contains(LobbyModID);
    const UZeroPay_ModLifecycleLibrary::EContentRoute Route = UZeroPay_ModLifecycleLibrary::DecideContentRoute(
        UZeroPay_ModLifecycleLibrary::IsSessionLobbyWorld(World), bTravelPublished, bEnteringLobby,
        LobbyProblems.Num(), LobbyVersionProblems, GameProblems.Num());
    if (Route == UZeroPay_ModLifecycleLibrary::EContentRoute::Disconnect)
    {
        // The server keeps its lobby content at the version it started with; a different copy cannot be substituted
        const FString Message = LobbyProblems.Num() > 0
            ? FString::Printf(TEXT("This server's lobby uses different mod versions than yours: %s. The server keeps its lobby version until it restarts, so you cannot join it with this version."), *Report)
            : FString::Printf(TEXT("This match uses different mod versions than yours: %s."), *Report);
        UE_LOG(LogZeroPay, Error, TEXT("[Mods] %s"), *Message);
        UZeroPay_InternalDebugFunctionLibrary::PrintInternalString(nullptr, nullptr, Message, FDebugConsoleLevel::Error);
        if (GEngine)
        {
            GEngine->BroadcastNetworkFailure(World, World->GetNetDriver(), ENetworkFailure::OutdatedClient, Message);
        }
        return;
    }

    // In the lobby, before the transition: go through the main menu, which downloads the destination content and
    // rejoins. The travel information comes from the server's published transition (GameState SessionTravel); it is
    // stored again right before leaving, so the main menu never acts on an older or cancelled transition.
    const FString Message = FString::Printf(TEXT("The server is moving to content you do not have at its version: %s. Downloading it and rejoining."), *Report);
    UE_LOG(LogZeroPay, Warning, TEXT("[Mods] %s"), *Message);
    UZeroPay_InternalDebugFunctionLibrary::PrintInternalString(nullptr, nullptr, Message, FDebugConsoleLevel::Warn);
    TWeakObjectPtr<UWorld> WeakWorld(World);
    TWeakObjectPtr<UZeroPay_GameInstance_r1> WeakThis(this);
    World->GetTimerManager().SetTimer(ContentRouteTimer, FTimerDelegate::CreateLambda([WeakWorld, WeakThis]()
    {
        UWorld* W = WeakWorld.Get();
        UZeroPay_GameInstance_r1* Self = WeakThis.Get();
        if (!W || !Self)
        {
            return;
        }
        const AZeroPay_GameState_r1* State = W->GetGameState<AZeroPay_GameState_r1>();
        if (State && State->SessionTravel.bActive)
        {
            Self->AppliedTravelState.Reset(); // apply again, whatever was applied before
            Self->HandleSessionTravel(W, State->SessionTravel);
        }
        else
        {
            // No transition to rejoin: the main menu must not act on older travel information
            UZeroPay_ModLifecycleLibrary::ClearTravelInformation(Self);
            UE_LOG(LogZeroPay, Warning, TEXT("[Travel] No published transition: leaving without rejoin information"));
        }
        UGameplayStatics::OpenLevel(W, FName(*UGameMapsSettings::GetGameDefaultMap()));
    }), 1.5f, false);
}

void UZeroPay_GameInstance_r1::HandleSessionTravel(UWorld* World, const FZeroPaySessionTravel& Travel)
{
    if (!World || World->GetNetMode() != NM_Client)
    {
        return; // servers and listen hosts store their own travel information (ServerLogic, PublishServerTravel)
    }
    const AGameStateBase* State = World->GetGameState();
    if (AppliedTravelState.Get() == State && AppliedTravelSequence == Travel.Sequence)
    {
        return; // applied already
    }
    AppliedTravelState = const_cast<AGameStateBase*>(State);
    AppliedTravelSequence = Travel.Sequence;

    if (Travel.bActive)
    {
        TArray<TPair<int64, FString>> Mods;
        for (int32 i = 0; i < Travel.ModIDs.Num(); ++i)
        {
            Mods.Emplace(Travel.ModIDs[i], Travel.ModNames.IsValidIndex(i) ? Travel.ModNames[i] : FString::Printf(TEXT("UGC%lld"), Travel.ModIDs[i]));
        }
        UZeroPay_ModLifecycleLibrary::SetTravelInformation(this, Travel.SessionID, Mods);
        UE_LOG(LogZeroPay, Log, TEXT("[Travel] Travel information received from the server: %d mod(s)%s"), Mods.Num(), Travel.SessionID.IsEmpty() ? TEXT(", no session id") : TEXT(""));
    }
    else
    {
        // The server stopped the transition: no download-and-rejoin for it
        World->GetTimerManager().ClearTimer(ContentRouteTimer);
        LastReportedVersionMismatch.Reset();
        UZeroPay_ModLifecycleLibrary::ClearTravelInformation(this);
        UE_LOG(LogZeroPay, Log, TEXT("[Travel] The server cancelled the transition: travel information cleared"));
    }
}

void UZeroPay_GameInstance_r1::HandleSessionLeft()
{
    UZeroPay_PakEngine* Pak = UZeroPay_PakEngine::Get();
    const TArray<int64> Owned = Pak->GetOwnedMods(UZeroPay_PakEngine::MakeOwnerKey(GetContentOwnerId(), EZeroPayModContentRole::SelectedLobby));
    const TArray<int64> OwnedGame = Pak->GetOwnedMods(UZeroPay_PakEngine::MakeOwnerKey(GetContentOwnerId(), EZeroPayModContentRole::Gameplay));
    if (Owned.Num() > 0 || OwnedGame.Num() > 0)
    {
        UE_LOG(LogZeroPay, Log, TEXT("[Mods] Session left: releasing %d lobby and %d gameplay mod(s)"), Owned.Num(), OwnedGame.Num());
    }
    Pak->ReleaseOwner(UZeroPay_PakEngine::MakeOwnerKey(GetContentOwnerId(), EZeroPayModContentRole::SelectedLobby));
    Pak->ReleaseOwner(UZeroPay_PakEngine::MakeOwnerKey(GetContentOwnerId(), EZeroPayModContentRole::Gameplay));

    // The lobby is deselected with the session; the saved selection stays (a later session selects it afresh)
    LobbyState = EZeroPayLobbyState::Standard;
    bLobbyActivationAttempted = false;
    bLobbyActivationCallPending = false;
    SessionLobbyModID = 0;
    ActiveLobbyModIDs.Reset();
    ActiveLobbyMap.Reset();
    LastReportedVersionMismatch.Reset();
    LastReportedUnverified.Reset();
}
