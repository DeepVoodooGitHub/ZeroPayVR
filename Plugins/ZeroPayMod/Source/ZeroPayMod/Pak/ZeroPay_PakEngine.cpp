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

UZeroPay_PakEngine* UZeroPay_PakEngine::Instance = nullptr;

bool UZeroPay_PakEngineLibrary::MountPak(const FString& PakFilePath, const FString& MountPoint, int32 PakOrder)
{
    return UZeroPay_PakEngine::Get()->MountPak(PakFilePath, MountPoint, PakOrder) ;
}

bool UZeroPay_PakEngineLibrary::UnmountPak(const FString& PakFilePath)
{
    return UZeroPay_PakEngine::Get()->UnmountPak(PakFilePath) ;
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

    bool bResult = false;
    if (MountPoint.Len() > 0)
        bResult = GetPakPlatformFile()->Mount(*PakFilePath, PakOrder, *MountPoint);
    else
        bResult = GetPakPlatformFile()->Mount(*PakFilePath, PakOrder, NULL);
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

bool UZeroPay_PakEngine::UnmountPak(const FString& PakFilePath)
{
    return true;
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