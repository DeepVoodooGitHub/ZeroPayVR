// ZeroPay (2026-12-27): automation tests for the mod version identity rules (UZeroPay_ModLifecycleLibrary::CompareModVersions).
// Run: Session Frontend > Automation, or "Automation RunTests ZeroPay.ModLifecycle". Uses a temporary state.json for the
// unused fixture id 99920070 under Saved/Mods and deletes it afterwards.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ModSupport/ZeroPay_ModLifecycle.h"
#include "ModSupport/ZeroPay_ModEngine.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace ZeroPayModLifecycleTests
{
	static const int64 FixtureModID = 99920070;

	static FString FixtureDir()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), FString::Printf(TEXT("Mods/%lld"), FixtureModID));
	}

	static bool WriteFixtureState(const FString& Version, int64 FileID)
	{
		const FString Json = FString::Printf(TEXT("{\"file_id\": %lld, \"date_updated\": 0, \"category_flags\": 0, \"file_version\": \"%s\"}"), FileID, *Version);
		return FFileHelper::SaveStringToFile(Json, *FPaths::Combine(FixtureDir(), TEXT("state.json")));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FZeroPayModVersionIdentityTest, "ZeroPay.ModLifecycle.VersionIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FZeroPayModVersionIdentityTest::RunTest(const FString& Parameters)
{
	using namespace ZeroPayModLifecycleTests;
	const FModioPlatform Here = UZeroPay_ModEngine::GetPlatform();
	const FModioPlatform Other = Here == FModioPlatform::ModIOPlatform_LinuxServer ? FModioPlatform::ModIOPlatform_Windows : FModioPlatform::ModIOPlatform_LinuxServer;

	struct FCase
	{
		const TCHAR* Name;
		const TCHAR* LocalVersion;
		int64 LocalFileID;
		const TCHAR* ServerVersion;
		int64 ServerFileID;
		bool bSamePlatform;
		EZeroPayVersionMatch Expected;
	};
	const FCase Cases[] = {
		{ TEXT("different zp-r1 tags, same file id"),      TEXT("zp-r1:1000"), 5, TEXT("zp-r1:2000"), 5, true,  EZeroPayVersionMatch::Different },
		{ TEXT("different zp-r1 tags, other platform"),    TEXT("zp-r1:1000"), 5, TEXT("zp-r1:2000"), 6, false, EZeroPayVersionMatch::Different },
		{ TEXT("same zp-r1 tag, other platform"),          TEXT("zp-r1:1000"), 5, TEXT("zp-r1:1000"), 6, false, EZeroPayVersionMatch::Same },
		{ TEXT("tagged server, untagged local"),           TEXT(""),           5, TEXT("zp-r1:1000"), 5, true,  EZeroPayVersionMatch::Different },
		{ TEXT("untagged server, tagged local"),           TEXT("zp-r1:1000"), 5, TEXT(""),           5, true,  EZeroPayVersionMatch::Different },
		{ TEXT("untagged, same file, same platform"),      TEXT(""),           5, TEXT(""),           5, true,  EZeroPayVersionMatch::Same },
		{ TEXT("untagged, other file, same platform"),     TEXT(""),           5, TEXT(""),           6, true,  EZeroPayVersionMatch::Different },
		{ TEXT("untagged, other platform"),                TEXT(""),           5, TEXT(""),           6, false, EZeroPayVersionMatch::Unverified },
		{ TEXT("untagged, local file id unknown"),         TEXT(""),           0, TEXT(""),           6, true,  EZeroPayVersionMatch::Unverified },
	};

	for (const FCase& Case : Cases)
	{
		if (!TestTrue(FString::Printf(TEXT("write fixture state (%s)"), Case.Name), WriteFixtureState(Case.LocalVersion, Case.LocalFileID)))
		{
			break;
		}
		FString LocalVersion;
		const EZeroPayVersionMatch Result = UZeroPay_ModLifecycleLibrary::CompareModVersions(FixtureModID, Case.ServerVersion, Case.ServerFileID, Case.bSamePlatform ? Here : Other, LocalVersion);
		TestEqual(FString::Printf(TEXT("%s: result"), Case.Name), static_cast<int32>(Result), static_cast<int32>(Case.Expected));
		TestEqual(FString::Printf(TEXT("%s: local version read"), Case.Name), LocalVersion, FString(Case.LocalVersion));
	}

	IFileManager::Get().DeleteDirectory(*FixtureDir(), false, true);
	TestFalse(TEXT("fixture removed"), IFileManager::Get().DirectoryExists(*FixtureDir()));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
