// (c) Ginger Ninja Games Ltd

#include "ZeroPay_PakEngine.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/Paths.h"
#include "Misc/CoreDelegates.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/AssetRegistryState.h"
#include "Modules/ModuleManager.h"
#include "Misc/FileHelper.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Misc/PackageName.h"
#include "Serialization/ArrayReader.h"
#include "ZeroPayMod.h"
#include "ModSupport/ZeroPay_ModEngine.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"

UZeroPay_PakEngine* UZeroPay_PakEngine::Instance = nullptr;

bool UZeroPay_PakEngineLibrary::MountPak(const FString& PakFilePath, const FString& MountPoint, int32 PakOrder)
{
    return UZeroPay_PakEngine::Get()->MountPak(PakFilePath, MountPoint, PakOrder) ;
}

bool UZeroPay_PakEngineLibrary::UnmountPak(const FString& PakFilePath)
{
    return UZeroPay_PakEngine::Get()->UnmountPak(PakFilePath) ;
}

void UZeroPay_PakEngineLibrary::QueueModContentRelease(int64 ModID)
{
    UZeroPay_PakEngine::Get()->UnmountPak(GetPakPath(ModID, UZeroPay_ModEngine::GetPlatform()));
}

bool UZeroPay_PakEngineLibrary::IsModPakMounted(int64 ModID)
{
    return UZeroPay_PakEngine::Get()->IsPakMounted(GetPakPath(ModID, UZeroPay_ModEngine::GetPlatform()));
}

void UZeroPay_PakEngineLibrary::GetPakMountState(int32& MountedPaks, int32& PendingReleases)
{
    MountedPaks = UZeroPay_PakEngine::Get()->GetMountedPakCount();
    PendingReleases = UZeroPay_PakEngine::Get()->GetPendingReleaseCount();
}

bool UZeroPay_PakEngineLibrary::IsUGCLevel(const UWorld* World)
{
    return World && World->GetOutermost()->GetName().StartsWith(TEXT("/Game/ZeroPayMods/"));
}

bool UZeroPay_PakEngineLibrary::IsValidMountPak(const FString& PakFilePath)
{
    return UZeroPay_PakEngine::Get()->IsValidMountPak(PakFilePath);
}

void UZeroPay_PakEngineLibrary::RegisterMountPoint(const FString& RootPath, const FString& ContentPath)
{
    return UZeroPay_PakEngine::Get()->RegisterMountPoint(RootPath, ContentPath);
}

void UZeroPay_PakEngineLibrary::UnRegisterMountPoint(const FString& RootPath, const FString& ContentPath)
{
    return UZeroPay_PakEngine::Get()->UnRegisterMountPoint(RootPath, ContentPath);
}

void UZeroPay_PakEngineLibrary::RegisterAssetRegistryFile(const FString& GamePath)
{
    FArrayReader SerializedData;

    if (FFileHelper::LoadFileToArray(SerializedData, *GamePath))
    {
        // Move to start again
        SerializedData.Seek(0);

        // Get registry module
        IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(AssetRegistryConstants::ModuleName).Get();

        FAssetRegistryState PakState;
        PakState.Load(SerializedData);
        AssetRegistry.AppendState(PakState);
    }
} 

FString UZeroPay_PakEngineLibrary::GetPakPath(int64 ModID, FModioPlatform Platform)
{
    FString BasePath = FPaths::ProjectSavedDir();
    FString ModFolderName = FString::Printf(TEXT("Mods/%lld"), ModID);
    FString DestinationPath = FPaths::Combine(BasePath, ModFolderName);

    switch (Platform)
    {
        case FModioPlatform::ModIOPlatform_Windows: return FPaths::Combine(DestinationPath, "Windows.pak"); break;
        case FModioPlatform::ModIOPlatform_Android: return FPaths::Combine(DestinationPath, "Android.pak"); break;
        case FModioPlatform::ModIOPlatform_LinuxServer: return FPaths::Combine(DestinationPath, "LinuxServer.pak"); break;
        default: break;
    }

    return TEXT("");
}

TArray<FString> UZeroPay_PakEngineLibrary::GetFilesInPak(const FString& PakAssetPath)
{
    return UZeroPay_PakEngine::Get()->GetFilesInPak(PakAssetPath);
}

UClass* UZeroPay_PakEngineLibrary::GetPakFileClass(const FString& AssetPath)
{
    return UZeroPay_PakEngine::Get()->LoadClassFromPak(AssetPath);
}

UObject* UZeroPay_PakEngineLibrary::GetPakFileObject(const FString& AssetPath)
{
    return UZeroPay_PakEngine::Get()->LoadObjectFromPak<UObject>(AssetPath);
}

UTexture2D* UZeroPay_PakEngineLibrary::GetPakFileTexture2D(const FString& AssetPath)
{
    return UZeroPay_PakEngine::Get()->LoadObjectFromPak<UTexture2D>(AssetPath);
}

UStaticMesh* UZeroPay_PakEngineLibrary::GetPakFileStaticMesh(const FString& AssetPath)
{
    return UZeroPay_PakEngine::Get()->LoadObjectFromPak<UStaticMesh>(AssetPath);
}

USkeletalMesh* UZeroPay_PakEngineLibrary::GetPakFileSkeletalMesh(const FString& AssetPath)
{
    return UZeroPay_PakEngine::Get()->LoadObjectFromPak<USkeletalMesh>(AssetPath);
}

USoundBase* UZeroPay_PakEngineLibrary::GetPakFileSound(const FString& AssetPath)
{
    return UZeroPay_PakEngine::Get()->LoadObjectFromPak<USoundBase>(AssetPath);
}

UMaterial* UZeroPay_PakEngineLibrary::GetPakFileMaterial(const FString& AssetPath)
{
    return UZeroPay_PakEngine::Get()->LoadObjectFromPak<UMaterial>(AssetPath);
}

UAnimSequence* UZeroPay_PakEngineLibrary::GetPakFileAnimSequence(const FString& AssetPath)
{
    return UZeroPay_PakEngine::Get()->LoadObjectFromPak<UAnimSequence>(AssetPath);
}

bool UZeroPay_PakEngineLibrary::GetPakFileText(const FString& AssetPath, FString& String)
{
    return UZeroPay_PakEngine::Get()->ReadStringFromPak(AssetPath, String);
}

bool UZeroPay_PakEngineLibrary::ValidateHardPackageDependencies(const FSoftObjectPath& RootAsset, TArray<FString>& OutMissingPackages)
{
    return UZeroPay_PakEngine::Get()->ValidateHardPackageDependencies(RootAsset, OutMissingPackages);
}


/* */

UZeroPay_PakEngine::UZeroPay_PakEngine()
{
#if WITH_EDITOR
    OriginalPlatformFile = nullptr ;
#endif
}

UZeroPay_PakEngine::~UZeroPay_PakEngine()
{
    if (ReleaseTickerHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(ReleaseTickerHandle);
    }

#if WITH_EDITOR
    if (OriginalPlatformFile)
    {
        FPlatformFileManager::Get().SetPlatformFile(*OriginalPlatformFile);
    }
#endif
}

bool UZeroPay_PakEngine::MountPak(const FString& PakFilePath, const FString& MountPoint, int32 PakOrder)
{
    if (!FPaths::FileExists(PakFilePath))
        return false;

    const FString Key = NormalisePakPath(PakFilePath);

    // Wanted again (e.g. the next match uses the same mod or a shared dependency): keep it, cancel its release
    if (PendingReleases.Remove(Key) > 0)
    {
        UE_LOG(LogZeroPay, Log, TEXT("[Pak] %s requested again: pending release cancelled"), *FPaths::GetCleanFilename(FPaths::GetPath(Key)));
    }

    // The engine does not reject a second mount of the same pak: never mount one twice
    if (MountedPaks.Contains(Key))
    {
        UE_LOG(LogZeroPay, Log, TEXT("[Pak] Mod %s pak already mounted, not mounting it again"), *FPaths::GetCleanFilename(FPaths::GetPath(Key)));
        return true;
    }

    bool bResult = false;
    if (MountPoint.Len() > 0)
        bResult = GetPakPlatformFile()->Mount(*PakFilePath, PakOrder, *MountPoint);
    else
        bResult = GetPakPlatformFile()->Mount(*PakFilePath, PakOrder, NULL);

    if (bResult)
    {
        MountedPaks.Add(Key);
        UE_LOG(LogZeroPay, Log, TEXT("[Pak] Mod %s pak mounted (%d mounted)"), *FPaths::GetCleanFilename(FPaths::GetPath(Key)), MountedPaks.Num());
    }
    return bResult;
}


bool UZeroPay_PakEngine::IsValidMountPak(const FString& PakFilePath)
{
    if (!FPaths::FileExists(PakFilePath))
        return false;

    return true;
}


FPakPlatformFile* UZeroPay_PakEngine::GetPakPlatformFile()
{
    if (!PakPlatformFile)
    {
        IPlatformFile* CurrentPlatformFile = FPlatformFileManager::Get().FindPlatformFile(TEXT("PakFile"));
        if (CurrentPlatformFile)
        {
            PakPlatformFile = static_cast<FPakPlatformFile*>(CurrentPlatformFile);
        }
        else
        {
            PakPlatformFile = new FPakPlatformFile();

            ensure(PakPlatformFile != nullptr);

            IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();

#if WITH_EDITOR
            // Record for editor, to unwind
            OriginalPlatformFile = &PlatformFile;
#endif

            if (PakPlatformFile->Initialize(&PlatformFile, TEXT("")))
            {
                FPlatformFileManager::Get().SetPlatformFile(*PakPlatformFile);
            }
            else
            {
                UE_LOG(LogTemp, Error, TEXT("UZeroPay_PakEngine::GetPakPlatformFile() failed"));
            }
        }
    }

    ensure(PakPlatformFile != nullptr);
    return PakPlatformFile;
}

FString UZeroPay_PakEngine::NormalisePakPath(const FString& PakFilePath)
{
    FString Full = FPaths::ConvertRelativePathToFull(PakFilePath);
    FPaths::NormalizeFilename(Full);
    return Full;
}

bool UZeroPay_PakEngine::GetModRootsForPak(const FString& PakFilePath, FString& OutMountRoot, FString& OutContentPath)
{
    // Mod paks live in Saved/Mods/<ModID>/<Platform>.pak and mount at /Game/ZeroPayMods/UGC<ModID>/ (see MountPakFiles)
    const FString ModFolder = FPaths::GetCleanFilename(FPaths::GetPath(NormalisePakPath(PakFilePath)));
    if (ModFolder.IsEmpty() || !ModFolder.IsNumeric())
    {
        return false;
    }
    OutMountRoot = FString::Printf(TEXT("/Game/ZeroPayMods/UGC%s/"), *ModFolder);
    OutContentPath = FString::Printf(TEXT("../../../ZeroPayMods/UGC%s/"), *ModFolder);
    return true;
}

int32 UZeroPay_PakEngine::CountLoadedPackagesUnder(const FString& MountRoot)
{
    int32 Count = 0;
    for (TObjectIterator<UPackage> It; It; ++It)
    {
        if (It->GetName().StartsWith(MountRoot))
        {
            ++Count;
        }
    }
    return Count;
}

bool UZeroPay_PakEngine::UnmountPak(const FString& PakFilePath)
{
    const FString Key = NormalisePakPath(PakFilePath);

    // Not mounted by us (never mounted, already released, editor content): nothing to do
    if (!MountedPaks.Contains(Key))
    {
        PendingReleases.Remove(Key);
        return true;
    }

    // Still owned by a session role (selected lobby, gameplay of another game instance): it stays mounted
    const int64 OwnedModID = ModIDFromPakKey(Key);
    if (const FModContentRecord* Record = ContentRecords.Find(OwnedModID))
    {
        if (Record->Owners.Num() > 0)
        {
            UE_LOG(LogZeroPay, Verbose, TEXT("[Pak] Release of UGC%lld skipped: still owned by %d owner(s)"), OwnedModID, Record->Owners.Num());
            return true;
        }
    }

    // Already waiting: repeat requests (shared dependencies, server + listen host) are merged
    if (PendingReleases.Contains(Key))
    {
        return true;
    }

    FPendingPakRelease Entry;
    if (!GetModRootsForPak(Key, Entry.MountRoot, Entry.ContentPath))
    {
        UE_LOG(LogZeroPay, Warning, TEXT("[Pak] Cannot release %s: not a mod pak path; it stays mounted"), *FPaths::GetCleanFilename(Key));
        return false;
    }
    Entry.QueuedTime = FPlatformTime::Seconds();
    PendingReleases.Add(Key, Entry);
    UE_LOG(LogZeroPay, Log, TEXT("[Pak] Release of %s queued: unmounts once nothing uses its content"), *Entry.MountRoot);

    // Content still in use (the mod's level is usually still up): wait on a ticker. Ask for a GC so the old world
    // and its packages go as soon as they are unreferenced.
    if (!ReleaseTickerHandle.IsValid())
    {
        ReleaseTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &UZeroPay_PakEngine::TickPendingReleases), 1.0f);
    }
    return true;
}

bool UZeroPay_PakEngine::TryReleaseNow(const FString& Key, FPendingPakRelease& Entry)
{
    if (IsAsyncLoading())
    {
        return false;
    }

    const int32 InUse = CountLoadedPackagesUnder(Entry.MountRoot);
    if (InUse > 0)
    {
        // Old world not torn down / garbage-collected yet, or something still references the mod
        if (Entry.Attempts == 1 || Entry.Attempts % 5 == 0)
        {
            if (GEngine)
            {
                GEngine->ForceGarbageCollection(true);
            }
        }
        // No time limit (2026-12-27): an in-use pak is never force-unmounted and never silently kept. The release keeps
        // waiting, and new matches are refused while it does (ZeroPay_ModLifecycleLibrary::BeginContentTransition).
        if (Entry.Attempts >= 30 && (!Entry.bWarned || Entry.Attempts % 60 == 0))
        {
            Entry.bWarned = true;
            UE_LOG(LogZeroPay, Warning, TEXT("[Pak] %s: %d package(s) still loaded after %d s; release still waiting (new matches are refused until it completes)"), *Entry.MountRoot, InUse, Entry.Attempts);
        }
        return false;
    }

    const bool bUnmounted = GetPakPlatformFile()->Unmount(*Key);
    FPackageName::UnRegisterMountPoint(Entry.MountRoot, Entry.ContentPath);
    MountedPaks.Remove(Key);
    ContentRecords.Remove(ModIDFromPakKey(Key));
    UE_LOG(LogZeroPay, Log, TEXT("[Pak] %s released (unmount %s) after %.1f s; %d pak(s) still mounted"),
        *Entry.MountRoot, bUnmounted ? TEXT("ok") : TEXT("FAILED"), FPlatformTime::Seconds() - Entry.QueuedTime, MountedPaks.Num());
    return true;
}

bool UZeroPay_PakEngine::TickPendingReleases(float DeltaTime)
{
    for (auto It = PendingReleases.CreateIterator(); It; ++It)
    {
        FPendingPakRelease& Entry = It.Value();
        ++Entry.Attempts;
        if (TryReleaseNow(It.Key(), Entry))
        {
            It.RemoveCurrent();
        }
    }

    if (PendingReleases.Num() == 0)
    {
        ReleaseTickerHandle.Reset();
        return false; // remove the ticker
    }
    return true;
}

/* >>> Mount ownership (ZeroPay, 2026-12-27) <<< */

FString UZeroPay_PakEngine::PakKeyForMod(int64 ModID)
{
    return NormalisePakPath(UZeroPay_PakEngineLibrary::GetPakPath(ModID, UZeroPay_ModEngine::GetPlatform()));
}

int64 UZeroPay_PakEngine::ModIDFromPakKey(const FString& Key)
{
    const FString ModFolder = FPaths::GetCleanFilename(FPaths::GetPath(Key));
    return ModFolder.IsNumeric() ? FCString::Strtoi64(*ModFolder, nullptr, 10) : 0;
}

FString UZeroPay_PakEngine::MakeOwnerKey(const FString& OwnerId, EZeroPayModContentRole Role)
{
    return OwnerId + (Role == EZeroPayModContentRole::SelectedLobby ? TEXT("|Lobby") : TEXT("|Gameplay"));
}

bool UZeroPay_PakEngine::IsLobbyOwnerKey(const FString& OwnerKey)
{
    return OwnerKey.EndsWith(TEXT("|Lobby"));
}

bool UZeroPay_PakEngine::MountModContent(int64 ModID, FString& OutError)
{
    const FString PakPath = UZeroPay_PakEngineLibrary::GetPakPath(ModID, UZeroPay_ModEngine::GetPlatform());
    if (!MountPak(PakPath, TEXT(""), 0))
    {
        OutError = FString::Printf(TEXT("UGC%lld: pak missing or could not be mounted"), ModID);
        return false;
    }
    const FString Root = FString::Printf(TEXT("/Game/ZeroPayMods/UGC%lld/"), ModID);
    const FString Content = FString::Printf(TEXT("../../../ZeroPayMods/UGC%lld/"), ModID);
    RegisterMountPoint(Root, Content);
    UZeroPay_PakEngineLibrary::RegisterAssetRegistryFile(Content + TEXT("AssetRegistry.bin"));
    return true;
}

bool UZeroPay_PakEngine::ClaimModContent(int64 ModID, const FString& OwnerKey, FString& OutError)
{
    const FString Key = PakKeyForMod(ModID);
    if (!MountedPaks.Contains(Key))
    {
        OutError = FString::Printf(TEXT("UGC%lld is not mounted"), ModID);
        return false;
    }

    if (PendingReleases.Remove(Key) > 0)
    {
        UE_LOG(LogZeroPay, Log, TEXT("[Pak] UGC%lld needed again: pending release cancelled"), ModID);
    }

    FModContentRecord& Record = ContentRecords.FindOrAdd(ModID);
    if (Record.ModID == 0)
    {
        // First owner: pin the version of the copy that is mounted (its files cannot change while it stays mounted)
        Record.ModID = ModID;
        int64 Flags = 0;
        UZeroPay_ModEngine::ReadModStateVersionInfo(ModID, Record.PinnedFileID, Record.PinnedDate, Record.PinnedVersion, Flags);
    }

    bool bAlreadyOwned = false;
    Record.Owners.Add(OwnerKey, &bAlreadyOwned);
    if (!bAlreadyOwned)
    {
        UE_LOG(LogZeroPay, Log, TEXT("[Pak] UGC%lld owned by %s (%d owner(s), version '%s')"), ModID, *OwnerKey, Record.Owners.Num(), *Record.PinnedVersion);
    }
    return true;
}

void UZeroPay_PakEngine::ReleaseOwner(const FString& OwnerKey, const TSet<int64>* Keep)
{
    TArray<int64> Unowned;
    for (auto& Pair : ContentRecords)
    {
        if (Keep && Keep->Contains(Pair.Key))
        {
            continue;
        }
        if (Pair.Value.Owners.Remove(OwnerKey) > 0)
        {
            UE_LOG(LogZeroPay, Log, TEXT("[Pak] UGC%lld released by %s (%d owner(s) left)"), Pair.Key, *OwnerKey, Pair.Value.Owners.Num());
            if (Pair.Value.Owners.Num() == 0)
            {
                Unowned.Add(Pair.Key);
            }
        }
    }
    for (const int64 ModID : Unowned)
    {
        UnmountPak(UZeroPay_PakEngineLibrary::GetPakPath(ModID, UZeroPay_ModEngine::GetPlatform()));
    }
}

TArray<int64> UZeroPay_PakEngine::GetOwnedMods(const FString& OwnerKey) const
{
    TArray<int64> Result;
    for (const auto& Pair : ContentRecords)
    {
        if (Pair.Value.Owners.Contains(OwnerKey))
        {
            Result.Add(Pair.Key);
        }
    }
    return Result;
}

bool UZeroPay_PakEngine::IsModOwned(int64 ModID) const
{
    const FModContentRecord* Record = ContentRecords.Find(ModID);
    return Record && Record->Owners.Num() > 0;
}

TArray<int64> UZeroPay_PakEngine::GetMountedModIDs() const
{
    TArray<int64> Result;
    for (const FString& Key : MountedPaks)
    {
        if (const int64 ModID = ModIDFromPakKey(Key))
        {
            Result.Add(ModID);
        }
    }
    return Result;
}

bool UZeroPay_PakEngine::IsModPinnedByLobby(int64 ModID) const
{
    if (const FModContentRecord* Record = ContentRecords.Find(ModID))
    {
        for (const FString& Owner : Record->Owners)
        {
            if (IsLobbyOwnerKey(Owner))
            {
                return true;
            }
        }
    }
    return false;
}

bool UZeroPay_PakEngine::CanReplaceModFiles(int64 ModID, FString& OutReason)
{
    const FString Key = PakKeyForMod(ModID);
    if (!MountedPaks.Contains(Key))
    {
        return true;
    }

    if (const FModContentRecord* Record = ContentRecords.Find(ModID))
    {
        if (Record->Owners.Num() > 0)
        {
            bool bLobby = false;
            for (const FString& Owner : Record->Owners)
            {
                bLobby |= IsLobbyOwnerKey(Owner);
            }
            OutReason = bLobby
                ? FString::Printf(TEXT("UGC%lld is part of the selected lobby (version '%s') and stays at that version while the lobby is selected. A newer version can only be used after the server restarts (or a new hosted session is started)."), ModID, *Record->PinnedVersion)
                : FString::Printf(TEXT("UGC%lld is mounted for the current match; its files cannot be replaced while it is in use."), ModID);
            return false;
        }
    }

    // Unowned: released content still unmounting, or a mount nothing claimed. One immediate attempt.
    if (!PendingReleases.Contains(Key))
    {
        UnmountPak(Key);
    }
    if (FPendingPakRelease* Entry = PendingReleases.Find(Key))
    {
        if (TryReleaseNow(Key, *Entry))
        {
            PendingReleases.Remove(Key);
            return true;
        }
        OutReason = FString::Printf(TEXT("UGC%lld is still being released (%d package(s) loaded); its files can be replaced once it has unmounted."), ModID, CountLoadedPackagesUnder(Entry->MountRoot));
        return false;
    }
    return !MountedPaks.Contains(Key);
}

bool UZeroPay_PakEngine::FlushPendingReleases(FString& OutStillWaiting)
{
    OutStillWaiting.Reset();
    for (auto It = PendingReleases.CreateIterator(); It; ++It)
    {
        if (TryReleaseNow(It.Key(), It.Value()))
        {
            It.RemoveCurrent();
            continue;
        }
        if (!OutStillWaiting.IsEmpty())
        {
            OutStillWaiting += TEXT(", ");
        }
        OutStillWaiting += FString::Printf(TEXT("UGC%lld (%d package(s) still loaded)"), ModIDFromPakKey(It.Key()), CountLoadedPackagesUnder(It.Value().MountRoot));
    }
    return PendingReleases.Num() == 0;
}

FString UZeroPay_PakEngine::DescribeContent() const
{
    FString Out = FString::Printf(TEXT("%d pak(s) mounted, %d release(s) pending"), MountedPaks.Num(), PendingReleases.Num());
    for (const FString& Key : MountedPaks)
    {
        const int64 ModID = ModIDFromPakKey(Key);
        const FModContentRecord* Record = ContentRecords.Find(ModID);
        TArray<FString> Owners = Record ? Record->Owners.Array() : TArray<FString>();
        Owners.Sort();
        Out += FString::Printf(TEXT("\n  UGC%lld%s owners=[%s] version='%s'"), ModID, PendingReleases.Contains(Key) ? TEXT(" (release pending)") : TEXT(""),
            *FString::Join(Owners, TEXT(", ")), Record ? *Record->PinnedVersion : TEXT(""));
    }
    return Out;
}

void UZeroPay_PakEngine::RegisterMountPoint(const FString& RootPath, const FString& ContentPath)
{
    FPackageName::RegisterMountPoint(RootPath, ContentPath);
}

void UZeroPay_PakEngine::UnRegisterMountPoint(const FString& RootPath, const FString& ContentPath)
{
    FPackageName::UnRegisterMountPoint(RootPath, ContentPath);
}

TArray<FString> UZeroPay_PakEngine::GetFilesInDirectory(const FString& Directory)
{
    FPakLoaderDirectoryVisitor Visitor;
    GetPakPlatformFile()->IterateDirectory(*Directory, Visitor);
    return Visitor.Files;
}

TArray<FString> UZeroPay_PakEngine::GetFilesInDirectoryRecursively(const FString& Directory)
{
    FPakLoaderDirectoryVisitor Visitor;
    GetPakPlatformFile()->IterateDirectoryRecursively(*Directory, Visitor);
    return Visitor.Files;
}

bool UZeroPay_PakEngine::DoesDirectoryExist(const FString& Directory)
{
    return GetPakPlatformFile()->DirectoryExists(*Directory);
}

bool UZeroPay_PakEngine::DoesFileExist(const FString& AssetPath)
{
    return GetPakPlatformFile()->FileExists(*AssetPath);
}

TArray<FString> UZeroPay_PakEngine::GetFilesInPak(const FString& PakFilename)
{
    FPakFile* Pak = nullptr;

    TRefCountPtr<FPakFile> PakFile = new FPakFile(GetPakPlatformFile(), *PakFilename, false);
    Pak = PakFile.GetReference();

    TArray<FString> PakItemsNames;
    if (Pak->IsValid())
    {
        // UE 5.9: FPakFile::FFilenameIterator is no longer copyable; collect the
        // filenames directly (identical enumeration, deleted entries still excluded).
        for (FPakFile::FFilenameIterator It(*Pak, false); It; ++It)
        {
            PakItemsNames.Add(It.Filename());
        }
    }

    PakFile.SafeRelease();
    return PakItemsNames;
}


UClass* UZeroPay_PakEngine::LoadClassFromPak(const FString& AssetPath)
{
    const FString Name = AssetPath + TEXT(".") + FPackageName::GetShortName(AssetPath) + TEXT("_C");
    return StaticLoadClass(UObject::StaticClass(), nullptr, *Name);
}

bool UZeroPay_PakEngine::ReadStringFromPak(const FString& AssetPath, FString& OutStr)
{
    return FFileHelper::LoadFileToString(OutStr, *AssetPath);
}

bool UZeroPay_PakEngine::ValidateHardPackageDependencies(
    const FSoftObjectPath& RootAsset,
    TArray<FString>& OutMissingPackages)
{
    OutMissingPackages.Reset();

    const FString RootPackageName = RootAsset.GetLongPackageName();

    if (RootPackageName.IsEmpty())
    {
        UE_LOG(LogTemp, Error,
            TEXT("ValidateHardPackageDependencies: Invalid root asset '%s'"),
            *RootAsset.ToString());

        OutMissingPackages.Add(TEXT("Invalid root package"));
        return false;
    }

    IAssetRegistry& AssetRegistry =
        FModuleManager::LoadModuleChecked<FAssetRegistryModule>(
            TEXT("AssetRegistry")).Get();

    TArray<FName> Pending;
    TSet<FName> Queued;
    TSet<FName> Visited;

    const FName RootPackage(*RootPackageName);

    Pending.Add(RootPackage);
    Queued.Add(RootPackage);

    int32 PackagesInspected = 0;
    int32 DependenciesChecked = 0;

    while (!Pending.IsEmpty())
    {
        const FName CurrentPackage = Pending.Pop();
        Queued.Remove(CurrentPackage);

        if (Visited.Contains(CurrentPackage))
        {
            continue;
        }

        Visited.Add(CurrentPackage);
        ++PackagesInspected;

        const FString CurrentPackageString =
            CurrentPackage.ToString();

        // Resolve the package to its mounted file.
        FString CurrentFilename;

        if (!FPackageName::DoesPackageExist(
            CurrentPackageString,
            &CurrentFilename,
            false))
        {
            OutMissingPackages.Add(CurrentPackageString);

            UE_LOG(LogTemp, Error,
                TEXT("ValidateHardPackageDependencies: Missing package '%s'"),
                *CurrentPackageString);

            return false;
        }

        // Read dependency information directly from the mounted package.
        IAssetRegistry::FLoadPackageRegistryData PackageData(
            true // bGetDependencies
        );

        AssetRegistry.LoadPackageRegistryData(
            CurrentFilename,
            PackageData);

        // If UE couldn't read anything from a package that definitely
        // exists, treat validation as failed rather than claiming success.
        if (PackageData.Data.IsEmpty() &&
            PackageData.DataDependencies.IsEmpty())
        {
            OutMissingPackages.Add(CurrentPackageString);

            UE_LOG(LogTemp, Error,
                TEXT("ValidateHardPackageDependencies: Unable to inspect package '%s'"),
                *CurrentPackageString);

            return false;
        }

        for (const FName& Dependency :
            PackageData.DataDependencies)
        {
            const FString DependencyString =
                Dependency.ToString();

            // Ignore engine/module dependencies.
            if (DependencyString.StartsWith(TEXT("/Script/")))
            {
                continue;
            }

            // Only validate dynamically-mounted ZeroPay mod packages.
            if (!DependencyString.StartsWith(
                TEXT("/Game/ZeroPayMods/")))
            {
                continue;
            }

            ++DependenciesChecked;

            FString DependencyFilename;

            if (!FPackageName::DoesPackageExist(
                DependencyString,
                &DependencyFilename,
                false))
            {
                OutMissingPackages.Add(DependencyString);

                UE_LOG(LogTemp, Error,
                    TEXT("ValidateHardPackageDependencies: MISSING dependency '%s' referenced by '%s'"),
                    *DependencyString,
                    *CurrentPackageString);

                return false;
            }

            // Inspect this dependency too, because the missing package
            // may be indirect:
            //
            // Map -> TeleporterLogic -> missing external UGC asset
            if (!Visited.Contains(Dependency) &&
                !Queued.Contains(Dependency))
            {
                Pending.Add(Dependency);
                Queued.Add(Dependency);
            }
        }
    }

    UE_LOG(LogTemp, Log,
        TEXT("ValidateHardPackageDependencies: SUCCESS - %d packages inspected, %d UGC dependencies checked"),
        PackagesInspected,
        DependenciesChecked);

    return true;
}