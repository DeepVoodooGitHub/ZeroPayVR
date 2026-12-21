// ZeroPay: minimal UGC (mod) packaging safety for the mod cook -> pak -> zip -> mod.io upload pipeline.
//
// Why (2026-12-18, UGC5199871): UE 5.9's UnrealPak refuses to overwrite an existing pak, the pipeline ran it through
// "cmd.exe /k" (exit code always 0) and the zip/upload steps then used the old UE 5.5 paks left in Saved/Workshop.
//
// What this does, and nothing more:
//  - UnrealPak runs directly with its real exit code, writing to a unique staging folder; the pak replaces
//    Saved/Workshop/<Platform>/<Platform>.pak only after a basic check (exists, non-empty, mount point
//    ../../../ZeroPayMods/UGC<ID>/, contains ZeroPayDefinition.uasset).
//  - Saved/Workshop/ZeroPayModPackagingState.json records the operation. It is reset (and old zips deleted) when a
//    Cook & Pack starts and becomes "Ready" only when every requested platform succeeded. Zip and upload are refused
//    unless the state is Ready, the platform was requested and the pak/zip was written by that operation.
//  - Optional diagnostic: console variable ZeroPay.UGC.VerifyPak 1 additionally runs "UnrealPak <pak> -Verify".

#pragma once

#include "CoreMinimal.h"

namespace ZeroPayModPackaging
{
	struct FModPakRequest
	{
		/** Saved/Workshop folder and file name: Windows, Android or LinuxServer. */
		FString PlatformFolder;
		/** UnrealPak platform: Windows, Android_ASTC or LinuxServer. */
		FString CookPlatform;
		/** UGC ID (mod.io mod ID). */
		FString UGCID;
		/** Response file written by the mod pipeline (unchanged format). */
		FString PakListPath;
	};

	/** Resets the packaging state for a new Cook & Pack and deletes the previous zips of all platforms. */
	bool BeginOperation(const FString& UGCID, const TArray<FString>& RequestedPlatformFolders, FString& OutError);

	/** Runs UnrealPak into a staging folder, checks the result and replaces the previous pak on success. */
	bool CreateModPak(const FModPakRequest& Request, FString& OutError);

	/** Marks the operation Ready (all requested platforms succeeded) or Failed. Returns true only if Ready. */
	bool CompleteOperation(bool bAllSucceeded, FString& OutError);

	/** Zip gate: the platform's pak was produced by the last Ready operation. */
	ZEROPAYEDITORBUTTONSPLUGIN_API bool CheckPakReadyForZip(const FString& PlatformFolder, FString& OutError);

	/** Upload gate: the platform's zip was written after the last Ready operation started, and ModID matches. */
	ZEROPAYEDITORBUTTONSPLUGIN_API bool CheckZipReadyForUpload(const FString& PlatformFolder, int64 ModID, FString& OutError);
}
