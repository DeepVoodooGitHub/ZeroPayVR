// ZeroPay: minimal UGC (mod) packaging safety. See ZeroPayModPackaging.h.

#include "ZeroPayModPackaging.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "IPlatformFilePak.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

DEFINE_LOG_CATEGORY_STATIC(LogZeroPayModPackaging, Log, All);

static TAutoConsoleVariable<bool> CVarZeroPayUGCVerifyPak(
	TEXT("ZeroPay.UGC.VerifyPak"),
	false,
	TEXT("ZeroPay UGC packaging diagnostic: also run 'UnrealPak <pak> -Verify' (full hash check) on every new mod pak."),
	ECVF_Default);

namespace ZeroPayModPackaging
{
namespace
{
	const TCHAR* const StatusInProgress = TEXT("InProgress");
	const TCHAR* const StatusReady = TEXT("Ready");
	const TCHAR* const StatusFailed = TEXT("Failed");

	/** File system time stamp tolerance when checking that a file was written during the operation. */
	const FTimespan TimeTolerance = FTimespan::FromSeconds(2.0);

	FCriticalSection StateLock;

	const TArray<FString>& AllPlatforms()
	{
		static const TArray<FString> Platforms = { TEXT("Windows"), TEXT("Android"), TEXT("LinuxServer") };
		return Platforms;
	}

	FString WorkshopDir()                  { return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Workshop"))); }
	FString StatePath()                    { return FPaths::Combine(WorkshopDir(), TEXT("ZeroPayModPackagingState.json")); }
	FString PakPath(const FString& P)      { return FPaths::Combine(WorkshopDir(), P, P + TEXT(".pak")); }
	FString ZipPath(const FString& P)      { return FPaths::Combine(WorkshopDir(), P, P + TEXT(".zip")); }

	bool SaveState(const TSharedRef<FJsonObject>& State, FString& OutError)
	{
		FString Text;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
		if (!FJsonSerializer::Serialize(State, Writer) ||
			!FFileHelper::SaveStringToFile(Text, *StatePath(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			OutError = FString::Printf(TEXT("Could not write %s."), *StatePath());
			return false;
		}
		return true;
	}

	TSharedPtr<FJsonObject> LoadState()
	{
		FString Text;
		TSharedPtr<FJsonObject> State;
		if (FFileHelper::LoadFileToString(Text, *StatePath()))
		{
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), State);
		}
		return State;
	}

	/** Loads the state, which must be Ready and include the platform. Returns the operation start time. */
	bool LoadReadyState(const FString& PlatformFolder, TSharedPtr<FJsonObject>& OutState, FDateTime& OutStartedUtc, FString& OutError)
	{
		OutState = LoadState();
		if (!OutState.IsValid() || OutState->GetStringField(TEXT("Status")) != StatusReady)
		{
			OutError = TEXT("The last UGC Cook & Pack did not complete successfully for all requested platforms. Run Cook & Pack again before zipping or uploading.");
			return false;
		}
		TArray<FString> Requested;
		OutState->TryGetStringArrayField(TEXT("RequestedPlatforms"), Requested);
		if (!Requested.Contains(PlatformFolder))
		{
			OutError = FString::Printf(TEXT("Platform %s was not packed by the last UGC Cook & Pack; its previous package must not be reused."), *PlatformFolder);
			return false;
		}
		if (!FDateTime::ParseIso8601(*OutState->GetStringField(TEXT("StartedUtc")), OutStartedUtc))
		{
			OutError = TEXT("The UGC packaging state file is invalid. Run Cook & Pack again.");
			return false;
		}
		return true;
	}

	bool WrittenSince(const FString& Path, const FDateTime& StartedUtc, FString& OutError)
	{
		IFileManager& FileManager = IFileManager::Get();
		if (FileManager.FileSize(*Path) <= 0)
		{
			OutError = FString::Printf(TEXT("%s does not exist or is empty."), *Path);
			return false;
		}
		if (FileManager.GetTimeStamp(*Path) < StartedUtc - TimeTolerance)
		{
			OutError = FString::Printf(TEXT("%s is older than the last UGC Cook & Pack (stale package)."), *Path);
			return false;
		}
		return true;
	}

	void LogLines(const FString& Label, FString& Pending, bool bFlush)
	{
		int32 NewLine = INDEX_NONE;
		while (Pending.FindChar(TEXT('\n'), NewLine))
		{
			const FString Line = Pending.Left(NewLine).TrimEnd();
			Pending.RightChopInline(NewLine + 1);
			if (!Line.IsEmpty())
			{
				UE_LOG(LogZeroPayModPackaging, Display, TEXT("[%s] %s"), *Label, *Line);
			}
		}
		if (bFlush)
		{
			const FString Rest = Pending.TrimStartAndEnd();
			if (!Rest.IsEmpty())
			{
				UE_LOG(LogZeroPayModPackaging, Display, TEXT("[%s] %s"), *Label, *Rest);
			}
			Pending.Reset();
		}
	}

	/** Runs an executable directly (no cmd.exe), logs its output and returns its real exit code. */
	bool RunProcess(const FString& Executable, const FString& Arguments, const FString& Label, int32& OutExitCode, FString& OutError)
	{
		// CreatePipe(bWritePipeLocal = false): the read end stays private to the editor, the write end is inheritable and
		// becomes the child's stdout/stderr. No stdin handle is passed (UE 5.9 rejects non-inheritable child handles).
		void* ReadPipe = nullptr;
		void* WritePipe = nullptr;
		if (!FPlatformProcess::CreatePipe(ReadPipe, WritePipe))
		{
			OutError = FString::Printf(TEXT("Could not create the output pipe for %s."), *Label);
			return false;
		}
		ON_SCOPE_EXIT { FPlatformProcess::ClosePipe(ReadPipe, WritePipe); };

		UE_LOG(LogZeroPayModPackaging, Display, TEXT("[%s] \"%s\" %s"), *Label, *Executable, *Arguments);
		FProcHandle Process = FPlatformProcess::CreateProc(*Executable, *Arguments,
			/*bLaunchDetached*/ false, /*bLaunchHidden*/ true, /*bLaunchReallyHidden*/ true,
			/*OutProcessID*/ nullptr, /*PriorityModifier*/ 0, /*OptionalWorkingDirectory*/ nullptr,
			/*PipeWriteChild*/ WritePipe, /*PipeReadChild*/ nullptr);
		if (!Process.IsValid())
		{
			OutError = FString::Printf(TEXT("Could not start %s."), *Executable);
			return false;
		}

		FString Pending;
		while (FPlatformProcess::IsProcRunning(Process))
		{
			Pending += FPlatformProcess::ReadPipe(ReadPipe);
			LogLines(Label, Pending, false);
			FPlatformProcess::Sleep(0.05f);
		}
		for (FString Chunk = FPlatformProcess::ReadPipe(ReadPipe); !Chunk.IsEmpty(); Chunk = FPlatformProcess::ReadPipe(ReadPipe))
		{
			Pending += Chunk; // drain what is still buffered after exit
		}
		LogLines(Label, Pending, true);

		OutExitCode = -1;
		const bool bHaveExitCode = FPlatformProcess::GetProcReturnCode(Process, &OutExitCode);
		FPlatformProcess::CloseProc(Process);
		if (!bHaveExitCode)
		{
			OutError = FString::Printf(TEXT("Could not read the exit code of %s."), *Label);
			return false;
		}
		UE_LOG(LogZeroPayModPackaging, Display, TEXT("[%s] Exit code %d"), *Label, OutExitCode);
		return true;
	}
} // anonymous namespace

bool BeginOperation(const FString& UGCID, const TArray<FString>& RequestedPlatformFolders, FString& OutError)
{
	FScopeLock Lock(&StateLock);
	IFileManager& FileManager = IFileManager::Get();

	// Invalidate first: from here on no earlier pak or zip passes the zip/upload gates.
	for (const FString& Path : { StatePath(), ZipPath(TEXT("Windows")), ZipPath(TEXT("Android")), ZipPath(TEXT("LinuxServer")) })
	{
		if (FileManager.FileExists(*Path) && !FileManager.Delete(*Path, false, true, true))
		{
			OutError = FString::Printf(TEXT("Could not delete %s (is it open in another program?)."), *Path);
			return false;
		}
	}

	TSharedRef<FJsonObject> State = MakeShared<FJsonObject>();
	State->SetStringField(TEXT("UGCID"), UGCID);
	State->SetStringField(TEXT("Status"), StatusInProgress);
	TArray<TSharedPtr<FJsonValue>> Platforms;
	for (const FString& Platform : RequestedPlatformFolders)
	{
		Platforms.Add(MakeShared<FJsonValueString>(Platform));
	}
	State->SetArrayField(TEXT("RequestedPlatforms"), Platforms);
	State->SetStringField(TEXT("StartedUtc"), FDateTime::UtcNow().ToIso8601());
	return SaveState(State, OutError);
}

bool CreateModPak(const FModPakRequest& Request, FString& OutError)
{
	IFileManager& FileManager = IFileManager::Get();
	const FString Label = Request.PlatformFolder + TEXT(" pak");

	// Unique staging folder; the previous pak is only replaced once the new one has been checked.
	const FString StagingDir = FPaths::Combine(WorkshopDir(), Request.PlatformFolder, TEXT("Staging_") + FGuid::NewGuid().ToString(EGuidFormats::Digits));
	const FString StagedPak = FPaths::Combine(StagingDir, Request.PlatformFolder + TEXT(".pak"));
	if (!FileManager.MakeDirectory(*StagingDir, /*Tree*/ true))
	{
		OutError = FString::Printf(TEXT("Could not create %s."), *StagingDir);
		return false;
	}
	ON_SCOPE_EXIT { FileManager.DeleteDirectory(*StagingDir, /*RequireExists*/ false, /*Tree*/ true); };

	const FString UnrealPak = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::EngineDir(), TEXT("Binaries/Win64/UnrealPak.exe")));
	const FString Arguments = FString::Printf(
		TEXT("\"%s\" -create=\"%s\" -platform=%s -multiprocess -patchpaddingalign=4096 -alignformemorymapping=4096"),
		*StagedPak, *Request.PakListPath, *Request.CookPlatform);
	int32 ExitCode = -1;
	if (!RunProcess(UnrealPak, Arguments, Label, ExitCode, OutError))
	{
		return false;
	}
	if (ExitCode != 0)
	{
		OutError = FString::Printf(TEXT("UnrealPak failed with exit code %d (see the [%s] lines in the Output Log)."), ExitCode, *Label);
		return false;
	}

	// Basic checks: exists, non-empty, mounts as this mod and contains its definition asset.
	if (FileManager.FileSize(*StagedPak) <= 0)
	{
		OutError = FString::Printf(TEXT("UnrealPak did not create %s."), *StagedPak);
		return false;
	}
	{
		const FString MountPoint = FString::Printf(TEXT("../../../ZeroPayMods/UGC%s/"), *Request.UGCID);
		TRefCountPtr<FPakFile> Pak = MakeRefCount<FPakFile>(&IPlatformFile::GetPlatformPhysical(), *StagedPak, /*bIsSigned*/ false);
		if (!Pak->IsValid() || Pak->GetMountPoint() != MountPoint ||
			Pak->Find(MountPoint + TEXT("ZeroPayDefinition.uasset"), nullptr) != FPakFile::EFindResult::Found)
		{
			OutError = FString::Printf(TEXT("%s is not a valid pak of UGC%s (expected mount point %s with ZeroPayDefinition.uasset)."),
				*StagedPak, *Request.UGCID, *MountPoint);
			return false;
		}
	}

	// Optional diagnostic: full hash verification by UnrealPak itself.
	if (CVarZeroPayUGCVerifyPak.GetValueOnAnyThread())
	{
		if (!RunProcess(UnrealPak, FString::Printf(TEXT("\"%s\" -Verify"), *StagedPak), Request.PlatformFolder + TEXT(" verify"), ExitCode, OutError))
		{
			return false;
		}
		if (ExitCode != 0)
		{
			OutError = FString::Printf(TEXT("UnrealPak -Verify failed for %s (exit code %d)."), *StagedPak, ExitCode);
			return false;
		}
	}

	const FString FinalPak = PakPath(Request.PlatformFolder);
	if (!FileManager.Move(*FinalPak, *StagedPak, /*Replace*/ true, /*EvenIfReadOnly*/ true))
	{
		OutError = FString::Printf(TEXT("Could not replace %s (is it open in another program?)."), *FinalPak);
		return false;
	}
	UE_LOG(LogZeroPayModPackaging, Display, TEXT("[%s] Created %s (%lld bytes)"), *Label, *FinalPak, FileManager.FileSize(*FinalPak));
	return true;
}

bool CompleteOperation(bool bAllSucceeded, FString& OutError)
{
	FScopeLock Lock(&StateLock);
	TSharedPtr<FJsonObject> State = LoadState();
	if (!State.IsValid())
	{
		OutError = TEXT("The UGC packaging state file is missing.");
		return false;
	}
	State->SetStringField(TEXT("Status"), bAllSucceeded ? StatusReady : StatusFailed);
	State->SetStringField(TEXT("CompletedUtc"), FDateTime::UtcNow().ToIso8601());
	if (!SaveState(State.ToSharedRef(), OutError))
	{
		return false;
	}
	UE_LOG(LogZeroPayModPackaging, Display, TEXT("UGC%s Cook & Pack %s"), *State->GetStringField(TEXT("UGCID")),
		bAllSucceeded ? TEXT("completed: ready for zip/upload") : TEXT("FAILED: zip/upload blocked"));
	return bAllSucceeded;
}

bool CheckPakReadyForZip(const FString& PlatformFolder, FString& OutError)
{
	FScopeLock Lock(&StateLock);
	TSharedPtr<FJsonObject> State;
	FDateTime StartedUtc;
	return LoadReadyState(PlatformFolder, State, StartedUtc, OutError) &&
		WrittenSince(PakPath(PlatformFolder), StartedUtc, OutError);
}

bool CheckZipReadyForUpload(const FString& PlatformFolder, int64 ModID, FString& OutError)
{
	FScopeLock Lock(&StateLock);
	TSharedPtr<FJsonObject> State;
	FDateTime StartedUtc;
	if (!LoadReadyState(PlatformFolder, State, StartedUtc, OutError))
	{
		return false;
	}
	const FString UGCID = State->GetStringField(TEXT("UGCID"));
	if (!UGCID.IsNumeric() || FCString::Atoi64(*UGCID) != ModID)
	{
		OutError = FString::Printf(TEXT("The packed mod is UGC%s but the upload targets mod ID %lld."), *UGCID, ModID);
		return false;
	}
	return WrittenSince(PakPath(PlatformFolder), StartedUtc, OutError) &&
		WrittenSince(ZipPath(PlatformFolder), StartedUtc, OutError);
}

} // namespace ZeroPayModPackaging
