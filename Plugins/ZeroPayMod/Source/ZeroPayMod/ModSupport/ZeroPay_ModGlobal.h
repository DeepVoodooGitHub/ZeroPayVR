// (c) Ginger Ninja Games Ltd

#pragma once

#include "CoreMinimal.h"

static FString FGameID = TEXT("10012");
// The mod.io game API key is NOT compiled in. It is read at runtime from [ZeroPay.ModIO] ApiKey in the
// engine config (git-ignored Config/GeneratedEngine.ini, staged into every package). See Docs/Credentials.md.
// Returns an empty string (and logs an error once, never the value) when it is not configured.
namespace ZeroPayModIO
{
	ZEROPAYMOD_API const FString& GetApiKey();
}

UENUM(BlueprintType)
enum class FModioPlatform : uint8
{
	ModIOPlatform_Windows   UMETA(DisplayName = "Windows"),
	ModIOPlatform_Android   UMETA(DisplayName = "Android"),
	ModIOPlatform_LinuxServer UMETA(DisplayName = "Linux Server")
};
