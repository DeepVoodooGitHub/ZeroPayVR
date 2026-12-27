// (c) Ginger Ninja Games Ltd

#pragma once

#include "IPlatformFilePak.h"
#include "Containers/Ticker.h"
#include "CoreMinimal.h"
#include "ModSupport/ZeroPay_ModGlobal.h"
#include "ZeroPay_PakEngine.generated.h"

/* ZeroPay (2026-12-27): why a mod's pak is mounted. Every mount used by a session is owned by a game instance in one
   of these roles; a pak is unmounted only when it has no owner left (shared dependencies stay mounted). */
UENUM(BlueprintType)
enum class EZeroPayModContentRole : uint8
{
    SelectedLobby UMETA(DisplayName = "Selected lobby mod and lobby dependencies"),
    Gameplay      UMETA(DisplayName = "Gameplay mods and gameplay dependencies")
};

/**
 * 
 */
UCLASS()
class ZEROPAYMOD_API UZeroPay_PakEngineLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    /* Mounts a PAK file at the given path */
    UFUNCTION(BlueprintCallable, Category = "ZeroPay Pak Management")
    static bool MountPak(const FString& PakFilePath, const FString& MountPoint, int32 PakOrder = 0);

    /* Releases (unmounts) a PAK file mounted by MountPak. The unmount is deferred until nothing uses the mod's content
       any more (no async loading, no loaded package under its /Game/ZeroPayMods/UGC<ID>/ root), so it is safe to call
       while the mod's level is still up. Repeat calls and paks that are not mounted are ignored (returns true). */
    UFUNCTION(BlueprintCallable, Category = "ZeroPay Pak Management")
    static bool UnmountPak(const FString& PakFilePath);

    /* Releases a mod's pak for this platform (see UnmountPak): used when a match is over. Safe to call repeatedly,
       for shared dependencies and for mods that were never mounted. A mod still owned by a session role (selected
       lobby, gameplay) stays mounted: use ZeroPay_ModLifecycleLibrary to release a role. */
    UFUNCTION(BlueprintCallable, Category = "ZeroPay Pak Management")
    static void QueueModContentRelease(int64 ModID);

    /* True while the mod's pak (this platform) is mounted through MountPak */
    UFUNCTION(BlueprintPure, Category = "ZeroPay Pak Management")
    static bool IsModPakMounted(int64 ModID);

    /* Number of paks mounted through MountPak, and of releases still waiting for their content to be unused */
    UFUNCTION(BlueprintPure, Category = "ZeroPay Pak Management")
    static void GetPakMountState(int32& MountedPaks, int32& PendingReleases);

    /* True if the world's level lives in a UGC mod (/Game/ZeroPayMods/) */
    UFUNCTION(BlueprintPure, Category = "ZeroPay Pak Management")
    static bool IsUGCLevel(const UWorld* World);

	/* Tests if a supplied path is to a valid Pak file (or not) */
	UFUNCTION(BlueprintCallable, Category = "ZeroPay Pak Management")
	static bool IsValidMountPak(const FString& PakFilePath);

	/* Registers a mount point */
	UFUNCTION(BlueprintCallable, Category = "ZeroPay Pak Management")
	static void RegisterMountPoint(const FString& RootPath, const FString& ContentPath);

	/* Unregister previous mount point */
	UFUNCTION(BlueprintCallable, Category = "ZeroPay Pak Management")
	static void UnRegisterMountPoint(const FString& RootPath, const FString& ContentPath);

	/* Registers / installed a new asset registry file */
	UFUNCTION(BlueprintCallable, Category = "ZeroPay Pak Management")
	static void RegisterAssetRegistryFile(const FString& GamePath) ;

    /* Get path to a Pak files location */
    UFUNCTION(BlueprintCallable, Category = "ZeroPay Pak Management")
    static FString GetPakPath(int64 ModID, FModioPlatform Platform);

	/* Returns all files present in a .pak file (as on disk) */
	UFUNCTION(BlueprintPure, Category = "ZeroPay Pak Management")
	static TArray<FString> GetFilesInPak(const FString& PakAssetPath);

	/* Loads a given class (i.e as BP) from a specified filepath (i.e. /Game/ZeroPayMods/UGC4991524/Levels/LVL_UGCTest_Persistant) */
	UFUNCTION(BlueprintPure, Category = "ZeroPay Pak Management")
	static UClass* GetPakFileClass(const FString& AssetPath);

	/* Loads an object from a pack file, cast this to a desired type */
	UFUNCTION(BlueprintPure, Category = "ZeroPay Pak Management")
	static UObject* GetPakFileObject(const FString& AssetPath);

	/* Support call to load UTexture2D asset from pak */
	UFUNCTION(BlueprintPure, Category = "ZeroPay Pak Management")
	static UTexture2D* GetPakFileTexture2D(const FString& AssetPath);

	/*  Support call load UStaticMesh asset from pak. */
	UFUNCTION(BlueprintPure, Category = "ZeroPay Pak Management")
	static UStaticMesh* GetPakFileStaticMesh(const FString& AssetPath);

	/*  Support call load USkeletalMesh asset from pak. */
	UFUNCTION(BlueprintPure, Category = "ZeroPay Pak Management")
	static USkeletalMesh* GetPakFileSkeletalMesh(const FString& AssetPath);

	/*  Support call load USoundBase asset from pak. */
	UFUNCTION(BlueprintPure, Category = "ZeroPay Pak Management")
	static USoundBase* GetPakFileSound(const FString& AssetPath);

	/*  Support call load UMaterial asset from pak. */
	UFUNCTION(BlueprintPure, Category = "ZeroPay Pak Management")
	static UMaterial* GetPakFileMaterial(const FString& AssetPath);

	/*  Support call  load UAnimSequence asset from pak. */
	UFUNCTION(BlueprintPure, Category = "ZeroPay Pak Management")
	static UAnimSequence* GetPakFileAnimSequence(const FString& AssetPath);

	/* Reads content as string */
	UFUNCTION(BlueprintPure, Category = "ZeroPay Pak Management")
	static bool GetPakFileText(const FString& AssetPath, FString& String);

	/* Reads content as string */
	UFUNCTION(BlueprintCallable, Category = "ZeroPay Pak Management")
	static bool ValidateHardPackageDependencies(const FSoftObjectPath& RootAsset, TArray<FString>& OutMissingPackages);

};

class ZEROPAYMOD_API FPakLoaderDirectoryVisitor : public IPlatformFile::FDirectoryVisitor
{
public:
	virtual bool Visit(const TCHAR* FilenameOrDirectory, bool bIsDirectory) override
	{
		if (!bIsDirectory)
		{
			Files.Add(FilenameOrDirectory);
		}
		return true;
	}

	TArray<FString> Files;
};

class ZEROPAYMOD_API UZeroPay_PakEngine
{
private:
    static UZeroPay_PakEngine* Instance;

#if WITH_EDITOR
    IPlatformFile* OriginalPlatformFile = nullptr ;
#endif
	FPakPlatformFile* PakPlatformFile = nullptr;

	// Pak bookkeeping (game thread). Keys are normalised full pak paths.
	struct FPendingPakRelease
	{
		FString MountRoot;		// e.g. /Game/ZeroPayMods/UGC123/
		FString ContentPath;	// e.g. ../../../ZeroPayMods/UGC123/
		double QueuedTime = 0.0;
		int32 Attempts = 0;
		bool bWarned = false;
	};
	TSet<FString> MountedPaks;
	TMap<FString, FPendingPakRelease> PendingReleases;
	FTSTicker::FDelegateHandle ReleaseTickerHandle;

public:
	// Mount ownership (ZeroPay, 2026-12-27). Process-wide, like the mounts themselves: in PIE and on a listen host
	// several game instances share one process, so each owner key names a game instance and a role.
	struct FModContentRecord
	{
		int64 ModID = 0;
		TSet<FString> Owners;		// "<game instance id>|<role>"
		FString PinnedVersion;		// release version / file of the copy mounted when it was first owned
		int64 PinnedFileID = 0;
		int64 PinnedDate = 0;
	};

private:
	TMap<int64, FModContentRecord> ContentRecords;

	static FString PakKeyForMod(int64 ModID);
	static int64 ModIDFromPakKey(const FString& Key);

	static FString NormalisePakPath(const FString& PakFilePath);
	static bool GetModRootsForPak(const FString& PakFilePath, FString& OutMountRoot, FString& OutContentPath);
	static int32 CountLoadedPackagesUnder(const FString& MountRoot);
	bool TryReleaseNow(const FString& Key, FPendingPakRelease& Entry);
	bool TickPendingReleases(float DeltaTime);

public:
    UZeroPay_PakEngine();
    ~UZeroPay_PakEngine();

    static UZeroPay_PakEngine* Get()
    {
        if (!Instance)
        {
            Instance = new UZeroPay_PakEngine();
        }

        return Instance;
    }

    bool MountPak(const FString& PakFilePath, const FString& MountPoint, int32 PakOrder = 0);
    bool UnmountPak(const FString& PakFilePath);
	bool IsPakMounted(const FString& PakFilePath) const { return MountedPaks.Contains(NormalisePakPath(PakFilePath)); }
	int32 GetMountedPakCount() const { return MountedPaks.Num(); }
	int32 GetPendingReleaseCount() const { return PendingReleases.Num(); }
	bool IsValidMountPak(const FString& PakFilePath);

	/* >>> Mount ownership (ZeroPay, 2026-12-27) <<< */
	static FString MakeOwnerKey(const FString& OwnerId, EZeroPayModContentRole Role);
	static bool IsLobbyOwnerKey(const FString& OwnerKey);

	// Mounts a mod's pak for this platform with its mount point and asset registry, as BPO_ModioEngine.MountPakFiles does
	bool MountModContent(int64 ModID, FString& OutError);
	bool IsModMounted(int64 ModID) const { return MountedPaks.Contains(PakKeyForMod(ModID)); }
	bool IsModPendingRelease(int64 ModID) const { return PendingReleases.Contains(PakKeyForMod(ModID)); }

	// Adds an owner to a mounted mod (cancelling a pending release). The first owner pins the mounted version.
	bool ClaimModContent(int64 ModID, const FString& OwnerKey, FString& OutError);
	// Removes an owner from every mod it owns (except Keep); mods left without owners are queued for release
	void ReleaseOwner(const FString& OwnerKey, const TSet<int64>* Keep = nullptr);
	TArray<int64> GetOwnedMods(const FString& OwnerKey) const;
	const FModContentRecord* FindContentRecord(int64 ModID) const { return ContentRecords.Find(ModID); }
	bool IsModOwned(int64 ModID) const;
	TArray<int64> GetMountedModIDs() const;
	// True while a selected lobby owns the mod (its mounted version is pinned for the lobby's lifetime)
	bool IsModPinnedByLobby(int64 ModID) const;

	// False (with the reason) while the mod is mounted: its files must not be replaced. An unowned mod waiting for
	// release is given one immediate release attempt first.
	bool CanReplaceModFiles(int64 ModID, FString& OutReason);
	// Gives every pending release one immediate attempt. False (with what is still waiting) if any remain.
	bool FlushPendingReleases(FString& OutStillWaiting);
	FString DescribeContent() const;

	void RegisterMountPoint(const FString& RootPath, const FString& ContentPath); 
	void UnRegisterMountPoint(const FString& RootPath, const FString& ContentPath);

	TArray<FString> GetFilesInDirectory(const FString& Directory) ;
	TArray<FString> GetFilesInDirectoryRecursively(const FString& Directory);

	FPakPlatformFile* GetPakPlatformFile();

	bool DoesDirectoryExist(const FString& Directory);

	bool DoesFileExist(const FString& AssetPath) ;

	TArray<FString> GetFilesInPak(const FString& PakFilename) ;

	UClass* LoadClassFromPak(const FString& AssetPath);
	
	template<class T>
	T* LoadObjectFromPak(const FString& Filepath)
	{
		const FString Name = T::StaticClass()->GetName() + TEXT("'") + Filepath + TEXT(".") + FPackageName::GetShortName(Filepath) + TEXT("'");
		return Cast<T>(StaticLoadObject(T::StaticClass(), nullptr, *Name));
	}

	bool ReadStringFromPak(const FString& AssetPath, FString& OutStr);

	bool ValidateHardPackageDependencies(const FSoftObjectPath& RootAsset, TArray<FString>& OutMissingPackages);
};
