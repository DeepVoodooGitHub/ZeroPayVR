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
#include "UObject/UnrealType.h"
#include "Engine/GameInstance.h"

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FZeroPayWorldInitContentTest, "ZeroPay.ModLifecycle.WorldInitContent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FZeroPayWorldInitContentTest::RunTest(const FString& Parameters)
{
	// Which mods belong to a world: match level = gameplay content (shared dependencies included), active custom lobby
	// = lobby content, anything else = nothing. Lobby-only mods are never part of a match world.
	const TArray<int64> Gameplay = { 7, 5, 3, 3, -1 }; // 3 = dependency shared with the lobby
	const TArray<int64> Lobby = { 9, 3, 1, 1 };
	TestEqual(TEXT("match world: gameplay content only, sorted, no duplicates"), UZeroPay_ModLifecycleLibrary::SelectWorldContent(true, false, Gameplay, Lobby), TArray<int64>({ 3, 5, 7 }));
	TestEqual(TEXT("active lobby world: lobby content only"), UZeroPay_ModLifecycleLibrary::SelectWorldContent(false, true, Gameplay, Lobby), TArray<int64>({ 1, 3, 9 }));
	TestEqual(TEXT("standard lobby / other world: nothing"), UZeroPay_ModLifecycleLibrary::SelectWorldContent(false, false, Gameplay, Lobby), TArray<int64>());

	// Only mods whose definition names an InitUGCObject are initialised (editor content: 6106253 WaW weapons has one,
	// 5199871 TDM has none, 99920051 does not exist)
	TestEqual(TEXT("InitUGCObject filter"), UZeroPay_ModLifecycleLibrary::FilterModsWithInitObject({ 5199871, 6106253, 99920051 }), TArray<int64>({ 6106253 }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FZeroPayTravelInformationTest, "ZeroPay.ModLifecycle.TravelInformation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FZeroPayTravelInformationTest::RunTest(const FString& Parameters)
{
	// The game instance's Blueprint travel information is written and cleared through its own functions
	UClass* GIClass = LoadClass<UGameInstance>(nullptr, TEXT("/ZeroPayMod/Blueprints/GameLogic/GameInstance/BP_ZP_GameInstance_r1.BP_ZP_GameInstance_r1_C"));
	if (!TestNotNull(TEXT("game instance class"), GIClass))
	{
		return false;
	}
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage(), GIClass);
	const FStrProperty* SessionProp = FindFProperty<FStrProperty>(GIClass, TEXT("TravelServerSessionID"));
	const FBoolProperty* FlagProp = FindFProperty<FBoolProperty>(GIClass, TEXT("TravelModDownloadRequired"));
	if (!TestNotNull(TEXT("TravelServerSessionID"), SessionProp) || !TestNotNull(TEXT("TravelModDownloadRequired"), FlagProp))
	{
		return false;
	}

	TestTrue(TEXT("set"), UZeroPay_ModLifecycleLibrary::SetTravelInformation(GI, TEXT("fixture-session"), { { 5199871, TEXT("TDM-Test") }, { 99920061, TEXT("Dependency") }, { 5199871, TEXT("duplicate") } }));
	TArray<TPair<int64, FString>> Mods;
	TestTrue(TEXT("read list"), UZeroPay_ModLifecycleLibrary::ReadModInfoProperty(GI, TEXT("TravelModIDs"), Mods));
	TestEqual(TEXT("two mods, duplicates merged"), Mods.Num(), 2);
	TestTrue(TEXT("first mod and name"), Mods.Num() == 2 && Mods[0].Key == 5199871 && Mods[0].Value == TEXT("TDM-Test") && Mods[1].Key == 99920061);
	TestEqual(TEXT("session id"), SessionProp->GetPropertyValue_InContainer(GI), FString(TEXT("fixture-session")));
	TestTrue(TEXT("travel flagged"), FlagProp->GetPropertyValue_InContainer(GI));

	TestTrue(TEXT("set again replaces the list"), UZeroPay_ModLifecycleLibrary::SetTravelInformation(GI, TEXT("second"), { { 6106253, TEXT("WaW") } }));
	Mods.Reset();
	UZeroPay_ModLifecycleLibrary::ReadModInfoProperty(GI, TEXT("TravelModIDs"), Mods);
	TestTrue(TEXT("only the new destination"), Mods.Num() == 1 && Mods[0].Key == 6106253);

	TestTrue(TEXT("clear"), UZeroPay_ModLifecycleLibrary::ClearTravelInformation(GI));
	TestFalse(TEXT("travel no longer flagged"), FlagProp->GetPropertyValue_InContainer(GI));
	GI->MarkAsGarbage();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FZeroPayContentRouteTest, "ZeroPay.ModLifecycle.ContentRoute",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FZeroPayContentRouteTest::RunTest(const FString& Parameters)
{
	// Client handling of missing or different session content (HandleSessionModContent)
	using R = UZeroPay_ModLifecycleLibrary::EContentRoute;
	struct FCase { const TCHAR* Name; bool bInLobby, bTravel, bEntering; int32 Lobby, LobbyVersion, Game; R Expected; };
	const FCase Cases[] = {
		{ TEXT("all installed"),                                           true,  true,  false, 0, 0, 0, R::None },
		{ TEXT("lobby, transition published, gameplay mod missing/different"), true, true, false, 0, 0, 1, R::MainMenuRejoin },
		{ TEXT("lobby, transition published, lobby dependency missing"),   true,  true,  false, 1, 0, 0, R::MainMenuRejoin },
		{ TEXT("lobby, published, running lobby version differs"),         true,  true,  false, 1, 1, 1, R::Disconnect },
		{ TEXT("published entry into a lobby mod, its version differs"),   true,  true,  true,  1, 1, 0, R::MainMenuRejoin },
		{ TEXT("lobby, nothing published, gameplay differs (as before)"),  true,  false, false, 0, 0, 1, R::MainMenuRejoin },
		{ TEXT("lobby, nothing published, lobby content missing (as before)"), true, false, false, 1, 0, 0, R::Disconnect },
		{ TEXT("inside a match, gameplay differs"),                        false, false, false, 0, 0, 1, R::Disconnect },
		{ TEXT("inside a match, published flag ignored"),                  false, true,  false, 0, 0, 1, R::Disconnect },
	};
	for (const FCase& Case : Cases)
	{
		TestEqual(Case.Name, (int32)UZeroPay_ModLifecycleLibrary::DecideContentRoute(Case.bInLobby, Case.bTravel, Case.bEntering, Case.Lobby, Case.LobbyVersion, Case.Game), (int32)Case.Expected);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
