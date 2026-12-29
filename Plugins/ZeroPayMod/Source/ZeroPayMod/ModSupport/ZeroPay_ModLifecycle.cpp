// (c) Ginger Ninja Games Ltd

#include "ModSupport/ZeroPay_ModLifecycle.h"
#include "ZeroPayMod.h"
#include "ModSupport/ZeroPay_ModEngine.h"
#include "Support/ZeroPay_UGCSupportUtils.h"
#include "VR/ZeroPay_GameInstance_r1.h"
#include "VR/ZeroPay_GameState_r1.h"
#include "VR/GameMode/ZeroPay_GameMode_r1.h"
#include "Debug/ZeroPay_InternalDebug.h"
#include "ZeroPayMod_DefinitionDataAsset.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/UnrealType.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/PanelWidget.h"
#include "Support/ZeroPay_MiscSupportUtils.h"
#include "Mods/ZeroPayMod_InitUGCObject.h"
#include "Kismet/GameplayStatics.h"

TArray<FString> UZeroPay_ModLifecycleLibrary::PendingRefusals;

namespace ZeroPayLifecycle
{
	static const TCHAR* ReleaseVersionPrefix = TEXT("zp-r1:");
	static const FName GameInstanceModIDsProperty(TEXT("ModIDs"));

	static bool FindModInfoFields(const UScriptStruct* Struct, const FInt64Property*& OutId, const FStrProperty*& OutName)
	{
		OutId = nullptr;
		OutName = nullptr;
		if (!Struct)
		{
			return false;
		}
		// Blueprint struct members are named "<Name>_<n>_<GUID>"
		for (TFieldIterator<FProperty> It(Struct); It; ++It)
		{
			const FString PropName = It->GetName();
			if (!OutId && PropName.StartsWith(TEXT("ModID")))
			{
				OutId = CastField<FInt64Property>(*It);
			}
			else if (!OutName && PropName.StartsWith(TEXT("Name")))
			{
				OutName = CastField<FStrProperty>(*It);
			}
		}
		return OutId != nullptr;
	}

	static void ReadEntries(const FArrayProperty* ArrayProp, const void* ArrayAddr, TArray<TPair<int64, FString>>& Out)
	{
		const FStructProperty* Inner = ArrayProp ? CastField<FStructProperty>(ArrayProp->Inner) : nullptr;
		const FInt64Property* IdProp = nullptr;
		const FStrProperty* NameProp = nullptr;
		if (!Inner || !ArrayAddr || !FindModInfoFields(Inner->Struct, IdProp, NameProp))
		{
			return;
		}
		FScriptArrayHelper Helper(ArrayProp, ArrayAddr);
		for (int32 i = 0; i < Helper.Num(); ++i)
		{
			const uint8* Elem = Helper.GetRawPtr(i);
			Out.Emplace(IdProp->GetPropertyValue_InContainer(Elem), NameProp ? NameProp->GetPropertyValue_InContainer(Elem) : FString());
		}
	}

	static bool AppendEntries(const FArrayProperty* ArrayProp, void* ArrayAddr, const TArray<TPair<int64, FString>>& Entries)
	{
		const FStructProperty* Inner = ArrayProp ? CastField<FStructProperty>(ArrayProp->Inner) : nullptr;
		const FInt64Property* IdProp = nullptr;
		const FStrProperty* NameProp = nullptr;
		if (!Inner || !ArrayAddr || !FindModInfoFields(Inner->Struct, IdProp, NameProp))
		{
			return false;
		}
		TArray<TPair<int64, FString>> Existing;
		ReadEntries(ArrayProp, ArrayAddr, Existing);
		FScriptArrayHelper Helper(ArrayProp, ArrayAddr);
		for (const TPair<int64, FString>& Entry : Entries)
		{
			if (Existing.ContainsByPredicate([&Entry](const TPair<int64, FString>& E) { return E.Key == Entry.Key; }))
			{
				continue;
			}
			const int32 Index = Helper.AddValue();
			uint8* Elem = Helper.GetRawPtr(Index);
			IdProp->SetPropertyValue_InContainer(Elem, Entry.Key);
			if (NameProp)
			{
				NameProp->SetPropertyValue_InContainer(Elem, Entry.Value);
			}
			Existing.Add(Entry);
		}
		return true;
	}

	static void ClearModInfoProperty(UObject* Object, FName PropertyName)
	{
		const FArrayProperty* ArrayProp = Object ? FindFProperty<FArrayProperty>(Object->GetClass(), PropertyName) : nullptr;
		if (ArrayProp)
		{
			FScriptArrayHelper(ArrayProp, ArrayProp->ContainerPtrToValuePtr<void>(Object)).EmptyValues();
		}
	}

	static int64 ModIDFromPackage(const FString& PackageName)
	{
		// /Game/ZeroPayMods/UGC<ID>/...
		static const FString Prefix(TEXT("/Game/ZeroPayMods/UGC"));
		if (!PackageName.StartsWith(Prefix))
		{
			return 0;
		}
		const FString Rest = PackageName.Mid(Prefix.Len());
		int32 Slash = INDEX_NONE;
		const FString Digits = Rest.FindChar(TEXT('/'), Slash) ? Rest.Left(Slash) : Rest;
		return Digits.IsNumeric() ? FCString::Strtoi64(*Digits, nullptr, 10) : 0;
	}

	static FString WorldPackage(const UWorld* World)
	{
		return World ? UWorld::RemovePIEPrefix(World->GetOutermost()->GetName()) : FString();
	}

	static bool IsStandardLobbyWorld(const UWorld* World)
	{
		return World && FPackageName::GetShortName(WorldPackage(World)) == AZeroPay_GameMode_r1::GetServerLobbyMapName();
	}

	static FString OwnerKey(const UZeroPay_GameInstance_r1* GI, EZeroPayModContentRole Role)
	{
		return UZeroPay_PakEngine::MakeOwnerKey(GI->GetContentOwnerId(), Role);
	}

	static void Report(const FString& Message, bool bError)
	{
		UZeroPay_InternalDebugFunctionLibrary::PrintInternalString(nullptr, nullptr, Message, bError ? FDebugConsoleLevel::Error : FDebugConsoleLevel::Log);
		if (bError)
		{
			UE_LOG(LogZeroPay, Error, TEXT("%s"), *Message);
		}
		else
		{
			UE_LOG(LogZeroPay, Log, TEXT("%s"), *Message);
		}
	}

	static void MarkLobbyFailed(UZeroPay_GameInstance_r1* GI, const FString& Reason)
	{
		if (!GI || GI->LobbyState != EZeroPayLobbyState::Activating)
		{
			return;
		}
		GI->LobbyState = EZeroPayLobbyState::Failed;
		GI->LastLobbyError = Reason;
		GI->SessionLobbyModID = 0;
		GI->ActiveLobbyModIDs.Reset();
		GI->ActiveLobbyMap.Reset();
		UZeroPay_PakEngine::Get()->ReleaseOwner(OwnerKey(GI, EZeroPayModContentRole::SelectedLobby));
		Report(FString::Printf(TEXT("[Lobby] The selected lobby mod UGC%lld could not be used: %s The standard ZeroPay lobby is used instead. The selection is not retried until the server restarts (or a new hosted session starts)."),
			GI->SelectedLobbyModID, *Reason), true);
	}

	// 2026-12-27: start of a server content transition: remember what is mounted now
	static void TakeTransitionBaseline(UZeroPay_GameInstance_r1* GI)
	{
		GI->ContentTransitionMountBaseline = TSet<int64>(UZeroPay_PakEngine::Get()->GetMountedModIDs());
		GI->bContentTransitionBaselineValid = true;
	}

	// A transition failed (or the next one starts after a failed one): release every pak mounted since the transition
	// began that nobody owns. The selected lobby, its dependencies and everything mounted before stay; owned mods (in
	// use by the lobby or another game instance) are never released. UnmountPak defers the unmount until no package of
	// the mod is loaded, so nothing in use is force-unmounted.
	static void ReleaseTransitionLeftovers(UZeroPay_GameInstance_r1* GI, const TCHAR* Why)
	{
		if (!GI || !GI->bContentTransitionBaselineValid)
		{
			return;
		}
		UZeroPay_PakEngine* Pak = UZeroPay_PakEngine::Get();
		TArray<FString> Released;
		for (const int64 ModID : Pak->GetMountedModIDs())
		{
			if (!GI->ContentTransitionMountBaseline.Contains(ModID) && !Pak->IsModOwned(ModID) && !Pak->IsModPendingRelease(ModID))
			{
				Pak->UnmountPak(UZeroPay_PakEngineLibrary::GetPakPath(ModID, UZeroPay_ModEngine::GetPlatform()));
				Released.Add(FString::Printf(TEXT("UGC%lld"), ModID));
			}
		}
		if (Released.Num() > 0)
		{
			UE_LOG(LogZeroPay, Log, TEXT("[Mods] %s: releasing content mounted only for it: %s"), Why, *FString::Join(Released, TEXT(", ")));
		}
	}

	// 2026-12-28: the published transition of this world (GameState SessionTravel) and the server's own travel
	// information are withdrawn when a transition starts afresh or fails, so no client or main menu acts on them
	static void CancelPublishedTravel(UZeroPay_GameInstance_r1* GI, const TCHAR* Why)
	{
		UWorld* World = GI ? GI->GetWorld() : nullptr;
		AZeroPay_GameState_r1* GS = World ? World->GetGameState<AZeroPay_GameState_r1>() : nullptr;
		const bool bWasPublished = GS && GS->SessionTravel.bActive;
		if (GS)
		{
			GS->CancelSessionTravel();
		}
		UZeroPay_ModLifecycleLibrary::ClearTravelInformation(GI);
		if (bWasPublished)
		{
			UE_LOG(LogZeroPay, Log, TEXT("[Travel] %s: the published transition is withdrawn"), Why);
		}
	}

	static void PublishServerTravelEntries(const UObject* WorldContextObject, const TArray<TPair<int64, FString>>& InEntries)
	{
		UZeroPay_GameInstance_r1* GI = UZeroPay_ModLifecycleLibrary::GetZeroPayGameInstance(WorldContextObject);
		UWorld* World = GI ? GI->GetWorld() : nullptr;
		if (!GI || !World)
		{
			return;
		}
		TArray<TPair<int64, FString>> Entries;
		TArray<FString> Names;
		for (const TPair<int64, FString>& Entry : InEntries)
		{
			if (Entry.Key > 0 && !Entries.ContainsByPredicate([&Entry](const TPair<int64, FString>& E) { return E.Key == Entry.Key; }))
			{
				Entries.Add(Entry);
				Names.Add(FString::Printf(TEXT("UGC%lld"), Entry.Key));
			}
		}
		const FString SessionID = AZeroPay_MiscSupportUtils::GetCurrentSessionID_AsString();
		UZeroPay_ModLifecycleLibrary::SetTravelInformation(GI, SessionID, Entries);
		if (AZeroPay_GameState_r1* GS = World->GetGameState<AZeroPay_GameState_r1>())
		{
			GS->PublishSessionTravel(SessionID, Entries);
		}
		UE_LOG(LogZeroPay, Log, TEXT("[Travel] Transition published to clients: %d mod(s) (%s)%s"), Entries.Num(), *FString::Join(Names, TEXT(", ")), SessionID.IsEmpty() ? TEXT(", no session id") : TEXT(""));
	}

	static bool CallExecuteLobbyMigration(AActor* ServerLogic, int64 LobbyModID, const FString& Name)
	{
		UFunction* Fn = ServerLogic ? ServerLogic->FindFunction(TEXT("ExecuteLobbyMigration")) : nullptr;
		if (!Fn)
		{
			return false;
		}

		uint8* Params = static_cast<uint8*>(FMemory::Malloc(FMath::Max<int32>(Fn->ParmsSize, 1), Fn->GetMinAlignment()));
		FMemory::Memzero(Params, Fn->ParmsSize);
		for (TFieldIterator<FProperty> It(Fn); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			It->InitializeValue_InContainer(Params);
		}

		// A lobby is a full mod: it is the "game-mode" entry of the settings, so BuildAssetListArray verifies and
		// mounts it like a match's main mod and AttemptServerTravelEvent travels to its persistent level
		bool bSet = false;
		if (const FStructProperty* SettingsProp = FindFProperty<FStructProperty>(Fn, TEXT("LobbySettings")))
		{
			void* Settings = SettingsProp->ContainerPtrToValuePtr<void>(Params);
			for (TFieldIterator<FProperty> It(SettingsProp->Struct); It; ++It)
			{
				const FString PropName = It->GetName();
				if (PropName.StartsWith(TEXT("GameModeModioID")))
				{
					if (const FInt64Property* P = CastField<FInt64Property>(*It))
					{
						P->SetPropertyValue_InContainer(Settings, LobbyModID);
						bSet = true;
					}
				}
				else if (PropName.StartsWith(TEXT("GameModeName")))
				{
					if (const FStrProperty* P = CastField<FStrProperty>(*It))
					{
						P->SetPropertyValue_InContainer(Settings, Name);
					}
				}
			}
		}

		if (bSet)
		{
			ServerLogic->ProcessEvent(Fn, Params);
		}

		for (TFieldIterator<FProperty> It(Fn); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			It->DestroyValue_InContainer(Params);
		}
		FMemory::Free(Params);
		return bSet;
	}
}

/* >>> Mod info arrays <<< */

DEFINE_FUNCTION(UZeroPay_ModLifecycleLibrary::execModIDsFromModInfoArray)
{
	Stack.MostRecentProperty = nullptr;
	Stack.StepCompiledIn<FArrayProperty>(nullptr);
	void* ArrayAddr = Stack.MostRecentPropertyAddress;
	FArrayProperty* ArrayProp = CastField<FArrayProperty>(Stack.MostRecentProperty);
	P_FINISH;

	P_NATIVE_BEGIN;
	TArray<TPair<int64, FString>> Entries;
	ZeroPayLifecycle::ReadEntries(ArrayProp, ArrayAddr, Entries);
	TArray<int64> IDs;
	for (const TPair<int64, FString>& Entry : Entries)
	{
		IDs.Add(Entry.Key);
	}
	*(TArray<int64>*)RESULT_PARAM = MoveTemp(IDs);
	P_NATIVE_END;
}

TArray<int64> UZeroPay_ModLifecycleLibrary::ModIDsFromModInfoArray(const TArray<int32>& ModInfos)
{
	check(0); // CustomThunk
	return TArray<int64>();
}

DEFINE_FUNCTION(UZeroPay_ModLifecycleLibrary::execAppendModIDsToModInfoArray)
{
	Stack.MostRecentProperty = nullptr;
	Stack.StepCompiledIn<FArrayProperty>(nullptr);
	void* ArrayAddr = Stack.MostRecentPropertyAddress;
	FArrayProperty* ArrayProp = CastField<FArrayProperty>(Stack.MostRecentProperty);
	P_GET_TARRAY(int64, ModIDs);
	P_GET_PROPERTY(FStrProperty, Name);
	P_FINISH;

	P_NATIVE_BEGIN;
	TArray<TPair<int64, FString>> Entries;
	for (const int64 ModID : ModIDs)
	{
		Entries.Emplace(ModID, Name);
	}
	ZeroPayLifecycle::AppendEntries(ArrayProp, ArrayAddr, Entries);
	P_NATIVE_END;
}

void UZeroPay_ModLifecycleLibrary::AppendModIDsToModInfoArray(TArray<int32>& ModInfos, const TArray<int64>& ModIDs, const FString& Name)
{
	check(0); // CustomThunk
}

DEFINE_FUNCTION(UZeroPay_ModLifecycleLibrary::execAddUnresolvedDependencies)
{
	P_GET_ENUM_REF(EZeroPayDependencyCheck, Result);
	Stack.MostRecentProperty = nullptr;
	Stack.StepCompiledIn<FArrayProperty>(nullptr);
	void* TravelAddr = Stack.MostRecentPropertyAddress;
	FArrayProperty* TravelProp = CastField<FArrayProperty>(Stack.MostRecentProperty);
	Stack.MostRecentProperty = nullptr;
	Stack.StepCompiledIn<FArrayProperty>(nullptr);
	void* DependencyAddr = Stack.MostRecentPropertyAddress;
	FArrayProperty* DependencyProp = CastField<FArrayProperty>(Stack.MostRecentProperty);
	P_FINISH;

	P_NATIVE_BEGIN;
	TArray<TPair<int64, FString>> TravelEntries, DependencyEntries;
	ZeroPayLifecycle::ReadEntries(TravelProp, TravelAddr, TravelEntries);
	ZeroPayLifecycle::ReadEntries(DependencyProp, DependencyAddr, DependencyEntries);
	TArray<int64> TravelIDs, DependencyIDs;
	for (const TPair<int64, FString>& Entry : TravelEntries)
	{
		TravelIDs.Add(Entry.Key);
	}
	for (const TPair<int64, FString>& Entry : DependencyEntries)
	{
		DependencyIDs.Add(Entry.Key);
	}

	const TArray<int64> Missing = GetUnresolvedDependencies(TravelIDs, DependencyIDs);
	if (Missing.Num() > 0)
	{
		TArray<TPair<int64, FString>> NewEntries;
		TArray<FString> Names;
		for (const int64 ModID : Missing)
		{
			NewEntries.Emplace(ModID, TEXT("Dependency"));
			Names.Add(FString::Printf(TEXT("UGC%lld"), ModID));
		}
		ZeroPayLifecycle::AppendEntries(DependencyProp, DependencyAddr, NewEntries);
		UE_LOG(LogZeroPay, Log, TEXT("[Mods] The travel content needs %d more dependenc%s: %s"), Missing.Num(), Missing.Num() == 1 ? TEXT("y") : TEXT("ies"), *FString::Join(Names, TEXT(", ")));
	}
	Result = Missing.Num() > 0 ? EZeroPayDependencyCheck::Missing : EZeroPayDependencyCheck::Complete;
	P_NATIVE_END;
}

void UZeroPay_ModLifecycleLibrary::AddUnresolvedDependencies(EZeroPayDependencyCheck& Result, const TArray<int32>& TravelModInfos, TArray<int32>& DependencyModInfos)
{
	check(0); // CustomThunk
}

/* >>> Travel information and mod initialisation (2026-12-28) <<< */

DEFINE_FUNCTION(UZeroPay_ModLifecycleLibrary::execPublishServerTravel)
{
	P_GET_OBJECT(UObject, WorldContextObject);
	Stack.MostRecentProperty = nullptr;
	Stack.StepCompiledIn<FArrayProperty>(nullptr);
	void* ArrayAddr = Stack.MostRecentPropertyAddress;
	FArrayProperty* ArrayProp = CastField<FArrayProperty>(Stack.MostRecentProperty);
	P_FINISH;

	P_NATIVE_BEGIN;
	TArray<TPair<int64, FString>> Entries;
	ZeroPayLifecycle::ReadEntries(ArrayProp, ArrayAddr, Entries);
	ZeroPayLifecycle::PublishServerTravelEntries(WorldContextObject, Entries);
	P_NATIVE_END;
}

void UZeroPay_ModLifecycleLibrary::PublishServerTravel(const UObject* WorldContextObject, const TArray<int32>& TravelModInfos)
{
	check(0); // CustomThunk
}

void UZeroPay_ModLifecycleLibrary::PublishServerTravelModIDs(const UObject* WorldContextObject, const TArray<int64>& ModIDs)
{
	TArray<TPair<int64, FString>> Entries;
	for (const int64 ModID : ModIDs)
	{
		Entries.Emplace(ModID, FString::Printf(TEXT("UGC%lld"), ModID));
	}
	ZeroPayLifecycle::PublishServerTravelEntries(WorldContextObject, Entries);
}

TArray<int64> UZeroPay_ModLifecycleLibrary::GetTravelInformationModIDs(const UObject* WorldContextObject)
{
	TArray<int64> Result;
	UZeroPay_GameInstance_r1* GI = GetZeroPayGameInstance(WorldContextObject);
	const FBoolProperty* Flag = GI ? FindFProperty<FBoolProperty>(GI->GetClass(), TEXT("TravelModDownloadRequired")) : nullptr;
	if (!Flag || !Flag->GetPropertyValue_InContainer(GI))
	{
		return Result;
	}
	TArray<TPair<int64, FString>> Entries;
	ReadModInfoProperty(GI, TEXT("TravelModIDs"), Entries);
	for (const TPair<int64, FString>& Entry : Entries)
	{
		Result.AddUnique(Entry.Key);
	}
	return Result;
}

bool UZeroPay_ModLifecycleLibrary::SetTravelInformation(UObject* GameInstance, const FString& SessionID, const TArray<TPair<int64, FString>>& Mods)
{
	UFunction* Fn = GameInstance ? GameInstance->FindFunction(TEXT("SetTravelInformation")) : nullptr;
	if (!Fn)
	{
		return false;
	}
	uint8* Params = static_cast<uint8*>(FMemory::Malloc(FMath::Max<int32>(Fn->ParmsSize, 1), Fn->GetMinAlignment()));
	FMemory::Memzero(Params, Fn->ParmsSize);
	for (TFieldIterator<FProperty> It(Fn); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
	{
		It->InitializeValue_InContainer(Params);
	}
	if (const FStrProperty* SessionProp = FindFProperty<FStrProperty>(Fn, TEXT("TravelServerSessionID")))
	{
		SessionProp->SetPropertyValue_InContainer(Params, SessionID);
	}
	bool bListSet = false;
	if (const FArrayProperty* ModsProp = FindFProperty<FArrayProperty>(Fn, TEXT("TravelModIDs")))
	{
		bListSet = ZeroPayLifecycle::AppendEntries(ModsProp, ModsProp->ContainerPtrToValuePtr<void>(Params), Mods);
	}
	if (bListSet)
	{
		GameInstance->ProcessEvent(Fn, Params);
	}
	for (TFieldIterator<FProperty> It(Fn); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
	{
		It->DestroyValue_InContainer(Params);
	}
	FMemory::Free(Params);
	return bListSet;
}

bool UZeroPay_ModLifecycleLibrary::ClearTravelInformation(UObject* GameInstance)
{
	UFunction* Fn = GameInstance ? GameInstance->FindFunction(TEXT("ClearTravelInformation")) : nullptr;
	if (!Fn || Fn->ParmsSize != 0)
	{
		return false;
	}
	GameInstance->ProcessEvent(Fn, nullptr);
	return true;
}

UZeroPay_ModLifecycleLibrary::EContentRoute UZeroPay_ModLifecycleLibrary::DecideContentRoute(bool bInLobby, bool bTravelPublished, bool bEnteringLobby, int32 LobbyProblems, int32 LobbyVersionProblems, int32 GameProblems)
{
	if (LobbyProblems <= 0 && GameProblems <= 0)
	{
		return EContentRoute::None;
	}
	// While the server moves to new content from a lobby, missing or different content is downloaded through the main
	// menu (rejoin with the published travel information). A different version of the lobby the session already runs
	// is never routed: the server keeps that version until it restarts, so a download could not fix it (it would loop).
	if (bInLobby && bTravelPublished && (LobbyVersionProblems <= 0 || bEnteringLobby))
	{
		return EContentRoute::MainMenuRejoin;
	}
	// Without a published transition: a lobby mismatch or a mismatch inside a match disconnects, missing or different
	// gameplay content in the lobby goes through the main menu (as before)
	if (LobbyProblems > 0 || !bInLobby)
	{
		return EContentRoute::Disconnect;
	}
	return EContentRoute::MainMenuRejoin;
}

TArray<int64> UZeroPay_ModLifecycleLibrary::SelectWorldContent(bool bMatchWorld, bool bActiveLobbyWorld, const TArray<int64>& GameplayOwned, const TArray<int64>& LobbyMods)
{
	TArray<int64> Result;
	const TArray<int64>& Source = bMatchWorld ? GameplayOwned : (bActiveLobbyWorld ? LobbyMods : TArray<int64>());
	for (const int64 ModID : Source)
	{
		if (ModID > 0)
		{
			Result.AddUnique(ModID);
		}
	}
	Result.Sort();
	return Result;
}

TArray<int64> UZeroPay_ModLifecycleLibrary::FilterModsWithInitObject(const TArray<int64>& ModIDs)
{
	TArray<int64> Result;
	for (const int64 ModID : ModIDs)
	{
		const UZeroPayMod_DefinitionDataAsset* Definition = LoadModDefinition(ModID);
		if (Definition && !Definition->Definition.InitUGCObject.IsNull())
		{
			Result.AddUnique(ModID);
		}
	}
	return Result;
}

bool UZeroPay_ModLifecycleLibrary::RunWorldInitObjects(const UObject* WorldContextObject)
{
	UZeroPay_GameInstance_r1* GI = GetZeroPayGameInstance(WorldContextObject);
	UWorld* World = GI ? GI->GetWorld() : nullptr;
	if (!GI || !World)
	{
		return false;
	}
	if (GI->InitialisedWorld.Get() == World)
	{
		UE_LOG(LogZeroPay, Log, TEXT("[Mods] Mod initialisation objects already ran for this world; not running them again"));
		return true;
	}

	const bool bMatchWorld = IsMatchLevel(World);
	const bool bActiveLobbyWorld = GI->LobbyState == EZeroPayLobbyState::Active && !GI->ActiveLobbyMap.IsEmpty()
		&& ZeroPayLifecycle::WorldPackage(World) == GI->ActiveLobbyMap;
	const TArray<int64> GameplayOwned = UZeroPay_PakEngine::Get()->GetOwnedMods(ZeroPayLifecycle::OwnerKey(GI, EZeroPayModContentRole::Gameplay));
	const TArray<int64> Content = SelectWorldContent(bMatchWorld, bActiveLobbyWorld, GameplayOwned, GI->ActiveLobbyModIDs);
	if (Content.Num() == 0 && World->IsPlayInEditor())
	{
		return false; // editor: mods are editor content, the caller keeps its editor test path
	}
	GI->InitialisedWorld = World;

	const TArray<int64> InitMods = FilterModsWithInitObject(Content);
	TArray<FString> Names;
	for (const int64 ModID : InitMods)
	{
		Names.Add(FString::Printf(TEXT("UGC%lld"), ModID));
	}
	UE_LOG(LogZeroPay, Log, TEXT("[Mods] Initialising %s content: %d mod(s), %d with an InitUGCObject%s%s"),
		bMatchWorld ? TEXT("match") : (bActiveLobbyWorld ? TEXT("lobby") : TEXT("no")), Content.Num(), InitMods.Num(),
		InitMods.Num() ? TEXT(": ") : TEXT(""), *FString::Join(Names, TEXT(", ")));

	for (const int64 ModID : InitMods)
	{
		UZeroPayMod_DefinitionDataAsset* Definition = LoadModDefinition(ModID);
		UClass* InitClass = Definition ? Definition->Definition.InitUGCObject.LoadSynchronous() : nullptr;
		AZeroPayMod_InitUGCObject* InitObject = InitClass ? Cast<AZeroPayMod_InitUGCObject>(World->SpawnActor(InitClass, &FTransform::Identity)) : nullptr;
		FString Message;
		if (!InitObject)
		{
			ZeroPayLifecycle::Report(FString::Printf(TEXT("[Mods] UGC%lld: its InitUGCObject could not be spawned (not a ZeroPayMod_InitUGCObject class?)"), ModID), true);
			continue;
		}
		if (InitObject->InitMod(Definition, Content, Message))
		{
			UE_LOG(LogZeroPay, Log, TEXT("[Mods] UGC%lld initialised"), ModID);
		}
		else
		{
			ZeroPayLifecycle::Report(FString::Printf(TEXT("[Mods] UGC%lld reported a failure in InitMod(): \"%s\""), ModID, *Message), true);
		}
	}
	return true;
}

bool UZeroPay_ModLifecycleLibrary::ReadModInfoProperty(UObject* Object, FName PropertyName, TArray<TPair<int64, FString>>& OutEntries)
{
	const FArrayProperty* Prop = Object ? FindFProperty<FArrayProperty>(Object->GetClass(), PropertyName) : nullptr;
	if (!Prop)
	{
		return false;
	}
	ZeroPayLifecycle::ReadEntries(Prop, Prop->ContainerPtrToValuePtr<void>(Object), OutEntries);
	return true;
}

bool UZeroPay_ModLifecycleLibrary::AppendModInfoProperty(UObject* Object, FName PropertyName, const TArray<TPair<int64, FString>>& Entries)
{
	const FArrayProperty* Prop = Object ? FindFProperty<FArrayProperty>(Object->GetClass(), PropertyName) : nullptr;
	return Prop && ZeroPayLifecycle::AppendEntries(Prop, Prop->ContainerPtrToValuePtr<void>(Object), Entries);
}

/* >>> Helpers <<< */

UZeroPay_GameInstance_r1* UZeroPay_ModLifecycleLibrary::GetZeroPayGameInstance(const UObject* WorldContextObject)
{
	if (const UZeroPay_GameInstance_r1* AsGI = Cast<UZeroPay_GameInstance_r1>(WorldContextObject))
	{
		return const_cast<UZeroPay_GameInstance_r1*>(AsGI);
	}
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetGameInstance<UZeroPay_GameInstance_r1>() : nullptr;
}

UZeroPayMod_DefinitionDataAsset* UZeroPay_ModLifecycleLibrary::LoadModDefinition(int64 ModID)
{
	if (ModID <= 0)
	{
		return nullptr;
	}
	const FString Package = FString::Printf(TEXT("/Game/ZeroPayMods/UGC%lld/ZeroPayDefinition"), ModID);
	if (!FPackageName::DoesPackageExist(Package))
	{
		return nullptr;
	}
	const FString ObjectPath = Package + TEXT(".ZeroPayDefinition");
	return Cast<UZeroPayMod_DefinitionDataAsset>(StaticLoadObject(UZeroPayMod_DefinitionDataAsset::StaticClass(), nullptr, *ObjectPath, nullptr, LOAD_NoWarn | LOAD_Quiet));
}

FString UZeroPay_ModLifecycleLibrary::GetInstalledVersion(int64 ModID)
{
	FString Version;
	int64 FileID = 0;
	GetInstalledVersionInfo(ModID, Version, FileID);
	return Version;
}

void UZeroPay_ModLifecycleLibrary::GetInstalledVersionInfo(int64 ModID, FString& OutVersion, int64& OutFileID)
{
	if (const UZeroPay_PakEngine::FModContentRecord* Record = UZeroPay_PakEngine::Get()->FindContentRecord(ModID))
	{
		OutVersion = Record->PinnedVersion; // the mounted copy
		OutFileID = Record->PinnedFileID;
		return;
	}
	int64 Date = 0, Flags = 0;
	UZeroPay_ModEngine::ReadModStateVersionInfo(ModID, OutFileID, Date, OutVersion, Flags);
}

EZeroPayVersionMatch UZeroPay_ModLifecycleLibrary::CompareModVersions(int64 ModID, const FString& ServerVersion, int64 ServerFileID, FModioPlatform ServerPlatform, FString& OutLocalVersion)
{
	int64 LocalFileID = 0;
	GetInstalledVersionInfo(ModID, OutLocalVersion, LocalFileID);

	const bool bServerRelease = IsReleaseVersion(ServerVersion);
	const bool bLocalRelease = IsReleaseVersion(OutLocalVersion);
	if (bServerRelease && bLocalRelease)
	{
		return ServerVersion == OutLocalVersion ? EZeroPayVersionMatch::Same : EZeroPayVersionMatch::Different;
	}
	if (bServerRelease != bLocalRelease)
	{
		// Release versions were introduced with the upload pipeline: a tagged and an untagged file are never one upload
		return EZeroPayVersionMatch::Different;
	}
	if (ServerPlatform == UZeroPay_ModEngine::GetPlatform() && ServerFileID > 0 && LocalFileID > 0)
	{
		return ServerFileID == LocalFileID ? EZeroPayVersionMatch::Same : EZeroPayVersionMatch::Different;
	}
	return EZeroPayVersionMatch::Unverified;
}

bool UZeroPay_ModLifecycleLibrary::IsReleaseVersion(const FString& Version)
{
	return Version.StartsWith(ZeroPayLifecycle::ReleaseVersionPrefix);
}


void UZeroPay_ModLifecycleLibrary::RefreshSessionModContent(UWorld* World)
{
	if (AZeroPay_GameState_r1* GS = World ? World->GetGameState<AZeroPay_GameState_r1>() : nullptr)
	{
		GS->RefreshSessionModContent();
	}
}

/* >>> Ownership <<< */

bool UZeroPay_ModLifecycleLibrary::ClaimModContent(const UObject* WorldContextObject, const TArray<int64>& ModIDs, EZeroPayModContentRole Role, FString& OutError)
{
	OutError.Reset();
	UZeroPay_GameInstance_r1* GI = GetZeroPayGameInstance(WorldContextObject);
	if (!GI)
	{
		OutError = TEXT("No ZeroPay game instance");
		return false;
	}
	bool bAll = true;
	for (const int64 ModID : ModIDs)
	{
		if (ModID <= 0)
		{
			continue;
		}
		FString Error;
		if (!UZeroPay_PakEngine::Get()->ClaimModContent(ModID, ZeroPayLifecycle::OwnerKey(GI, Role), Error))
		{
			OutError += (OutError.IsEmpty() ? TEXT("") : TEXT("; ")) + Error;
			bAll = false;
		}
	}
	return bAll;
}

void UZeroPay_ModLifecycleLibrary::ReleaseModContent(const UObject* WorldContextObject, EZeroPayModContentRole Role)
{
	if (UZeroPay_GameInstance_r1* GI = GetZeroPayGameInstance(WorldContextObject))
	{
		UZeroPay_PakEngine::Get()->ReleaseOwner(ZeroPayLifecycle::OwnerKey(GI, Role));
	}
}

FString UZeroPay_ModLifecycleLibrary::DescribeModContent()
{
	return UZeroPay_PakEngine::Get()->DescribeContent();
}

/* >>> Server transitions <<< */

bool UZeroPay_ModLifecycleLibrary::BeginContentTransition(const UObject* WorldContextObject, FString& OutReason)
{
	OutReason.Reset();
	PendingRefusals.Reset();

	UZeroPay_GameInstance_r1* GI = GetZeroPayGameInstance(WorldContextObject);
	if (!GI)
	{
		return true;
	}
	if (GI->LobbyState == EZeroPayLobbyState::Activating && !GI->bLobbyActivationCallPending
		&& FPlatformTime::Seconds() - GI->LobbyActivationStartSeconds < 120.0)
	{
		// The lobby's transition is still in progress: its mounts are not touched
		OutReason = TEXT("The selected lobby is still being prepared; a match can start once it is ready.");
		return false;
	}

	GI->bContentTransitionIsLobby = false;
	GI->bContentTransitionAborted = false;

	// Mounts left by an earlier transition that failed (including late download callbacks after it stopped)
	ZeroPayLifecycle::ReleaseTransitionLeftovers(GI, TEXT("Previous transition did not complete"));

	if (GI->LobbyState == EZeroPayLobbyState::Activating)
	{
		if (GI->bLobbyActivationCallPending)
		{
			GI->bLobbyActivationCallPending = false;
			GI->bContentTransitionIsLobby = true;
			ZeroPayLifecycle::TakeTransitionBaseline(GI);
			ZeroPayLifecycle::CancelPublishedTravel(GI, TEXT("New transition"));
			return true; // the selected lobby's own transition
		}
		// The lobby's transition stopped without completing (download or verification error, reported above)
		ZeroPayLifecycle::MarkLobbyFailed(GI, TEXT("its content could not be downloaded, verified or mounted (see the messages above)."));
	}

	FString StillWaiting;
	if (!UZeroPay_PakEngine::Get()->FlushPendingReleases(StillWaiting))
	{
		OutReason = FString::Printf(TEXT("A new match cannot start yet: content released by the previous match (or a deselected lobby) is still unmounting: %s. Try again shortly; if it does not clear, something still references that content (see the log)."), *StillWaiting);
		ZeroPayLifecycle::Report(OutReason, true);
		return false;
	}
	ZeroPayLifecycle::TakeTransitionBaseline(GI);
	ZeroPayLifecycle::CancelPublishedTravel(GI, TEXT("New transition"));
	return true;
}

bool UZeroPay_ModLifecycleLibrary::RequestModFileReplacement(int64 ModID, FString& OutReason)
{
	if (UZeroPay_PakEngine::Get()->CanReplaceModFiles(ModID, OutReason))
	{
		return true;
	}

	// 2026-12-27 review: the selected lobby keeps its pinned copy, and so does every match that uses it (a shared
	// dependency). That does not stop the match; the newer version is reported and used once the lobby is deselected.
	if (UZeroPay_PakEngine::Get()->IsModPinnedByLobby(ModID))
	{
		const UZeroPay_PakEngine::FModContentRecord* Record = UZeroPay_PakEngine::Get()->FindContentRecord(ModID);
		OutReason = FString::Printf(TEXT("UGC%lld stays at the selected lobby's version '%s' for this match; mod.io has a newer version, which is used after the server restarts (or a new hosted session starts). If the match content needs the newer version, restart the server."),
			ModID, Record ? *Record->PinnedVersion : TEXT(""));
		ZeroPayLifecycle::Report(FString::Printf(TEXT("[Mods] %s"), *OutReason), false);
		return false;
	}

	PendingRefusals.AddUnique(OutReason);
	ZeroPayLifecycle::Report(FString::Printf(TEXT("[Mods] A newer version of UGC%lld is available on mod.io but is not used: %s"), ModID, *OutReason), true);
	return false;
}

TArray<int64> UZeroPay_ModLifecycleLibrary::GetUnresolvedDependencies(const TArray<int64>& MainModIDs, const TArray<int64>& DependencyModIDs)
{
	TSet<int64> Known;
	TArray<int64> Queue;
	TArray<int64> ModIDs = MainModIDs;
	ModIDs.Append(DependencyModIDs);
	for (const int64 ModID : ModIDs)
	{
		if (ModID > 0 && !Known.Contains(ModID))
		{
			Known.Add(ModID);
			Queue.Add(ModID);
		}
	}

	TArray<int64> Unresolved;
	for (int32 i = 0; i < Queue.Num(); ++i)
	{
		const UZeroPayMod_DefinitionDataAsset* Definition = LoadModDefinition(Queue[i]); // mounted mods only
		if (!Definition)
		{
			continue;
		}
		for (const FString& Dependency : Definition->Definition.UGCDependancies)
		{
			const int64 DepID = AZeroPay_UGCSupportUtils::GetUGCIdFromString(Dependency);
			if (DepID > 0 && !Known.Contains(DepID))
			{
				Known.Add(DepID);
				Queue.Add(DepID);
				Unresolved.Add(DepID);
			}
		}
	}
	return Unresolved;
}

bool UZeroPay_ModLifecycleLibrary::CommitServerTravelContent(const UObject* WorldContextObject, const TArray<int64>& TravelModIDs, FString& OutReason)
{
	OutReason.Reset();
	UZeroPay_GameInstance_r1* GI = GetZeroPayGameInstance(WorldContextObject);
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	if (!GI)
	{
		return true;
	}

	// A transition that has already failed (ResetServer ran) never continues, even if a later callback arrives
	if (GI->bContentTransitionAborted)
	{
		OutReason = TEXT("The transition was already stopped after an error (see the messages above).");
		return false;
	}

	const bool bLobby = GI->bContentTransitionIsLobby && GI->LobbyState == EZeroPayLobbyState::Activating;

	if (PendingRefusals.Num() > 0)
	{
		OutReason = FString::Printf(TEXT("%s was not started. %s No other version was used in its place."),
			bLobby ? TEXT("The selected lobby") : TEXT("The match"), *FString::Join(PendingRefusals, TEXT(" ")));
		PendingRefusals.Reset();
		if (bLobby)
		{
			ZeroPayLifecycle::MarkLobbyFailed(GI, OutReason);
		}
		else
		{
			ZeroPayLifecycle::Report(OutReason, true);
		}
		ZeroPayLifecycle::ReleaseTransitionLeftovers(GI, TEXT("Transition refused"));
		return false;
	}

	TArray<int64> IDs;
	for (const int64 ModID : TravelModIDs)
	{
		if (ModID > 0)
		{
			IDs.AddUnique(ModID);
		}
	}

	if (bLobby)
	{
		if (!ActivateSelectedLobby(WorldContextObject, GI, IDs, OutReason))
		{
			ZeroPayLifecycle::MarkLobbyFailed(GI, OutReason); // also releases the lobby claims made above
			ZeroPayLifecycle::ReleaseTransitionLeftovers(GI, TEXT("Selected lobby refused"));
			return false;
		}
	}
	else
	{
		const FString GameplayOwner = ZeroPayLifecycle::OwnerKey(GI, EZeroPayModContentRole::Gameplay);
		const TSet<int64> OwnedBefore(UZeroPay_PakEngine::Get()->GetOwnedMods(GameplayOwner));
		FString ClaimError;
		if (!ClaimModContent(WorldContextObject, IDs, EZeroPayModContentRole::Gameplay, ClaimError))
		{
			OutReason = FString::Printf(TEXT("The match was not started: its content is not mounted (%s)."), *ClaimError);
			ZeroPayLifecycle::Report(OutReason, true);
			UZeroPay_PakEngine::Get()->ReleaseOwner(GameplayOwner, &OwnedBefore); // only the claims made just now
			ZeroPayLifecycle::ReleaseTransitionLeftovers(GI, TEXT("Match refused"));
			return false;
		}
	}

	// Committed: everything this transition uses is owned now
	GI->bContentTransitionBaselineValid = false;
	GI->bContentTransitionIsLobby = false;
	RefreshSessionModContent(World);
	return true;
}

void UZeroPay_ModLifecycleLibrary::ReleaseServerTravelContent(const UObject* WorldContextObject, const TArray<int64>& ModIDs)
{
	UZeroPay_GameInstance_r1* GI = GetZeroPayGameInstance(WorldContextObject);
	if (GI)
	{
		GI->bContentTransitionAborted = true;
		ZeroPayLifecycle::MarkLobbyFailed(GI, TEXT("its content could not be downloaded, verified, mounted or loaded (see the messages above)."));
		UZeroPay_PakEngine::Get()->ReleaseOwner(ZeroPayLifecycle::OwnerKey(GI, EZeroPayModContentRole::Gameplay));
	}

	// Mounted by the failed transition but not owned yet
	for (const int64 ModID : ModIDs)
	{
		if (ModID > 0 && !UZeroPay_PakEngine::Get()->IsModOwned(ModID))
		{
			UZeroPay_PakEngine::Get()->UnmountPak(UZeroPay_PakEngineLibrary::GetPakPath(ModID, UZeroPay_ModEngine::GetPlatform()));
		}
	}
	ZeroPayLifecycle::ReleaseTransitionLeftovers(GI, TEXT("Server transition failed"));
	ZeroPayLifecycle::CancelPublishedTravel(GI, TEXT("Server transition failed"));
	RefreshSessionModContent(GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr);
}

void UZeroPay_ModLifecycleLibrary::AbortContentTransition(const UObject* WorldContextObject, const FString& Reason)
{
	UZeroPay_GameInstance_r1* GI = GetZeroPayGameInstance(WorldContextObject);
	if (!GI)
	{
		return;
	}
	GI->bContentTransitionAborted = true;
	if (GI->bContentTransitionIsLobby && GI->LobbyState == EZeroPayLobbyState::Activating)
	{
		GI->bContentTransitionIsLobby = false;
		ZeroPayLifecycle::MarkLobbyFailed(GI, FString::Printf(TEXT("its content could not be downloaded or verified (%s)."), *Reason.TrimStartAndEnd()));
	}
	// The baseline stays valid: a download callback that still mounts a pak after this is released by the next
	// BeginContentTransition
	ZeroPayLifecycle::ReleaseTransitionLeftovers(GI, TEXT("Transition stopped after an error"));
	ZeroPayLifecycle::CancelPublishedTravel(GI, TEXT("Transition stopped after an error"));
}

void UZeroPay_ModLifecycleLibrary::ReleaseGameplayContent(const UObject* WorldContextObject)
{
	ReleaseModContent(WorldContextObject, EZeroPayModContentRole::Gameplay);
	RefreshSessionModContent(GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr);
}

FString UZeroPay_ModLifecycleLibrary::GetLobbyDestinationMap(const UObject* WorldContextObject)
{
	const UZeroPay_GameInstance_r1* GI = GetZeroPayGameInstance(WorldContextObject);
	if (GI && GI->LobbyState == EZeroPayLobbyState::Active && !GI->ActiveLobbyMap.IsEmpty())
	{
		return GI->ActiveLobbyMap;
	}
	return AZeroPay_GameMode_r1::GetServerLobbyMapName();
}

bool UZeroPay_ModLifecycleLibrary::IsSessionLobbyWorld(const UWorld* World)
{
	if (!World)
	{
		return false;
	}
	const FString Package = ZeroPayLifecycle::WorldPackage(World);
	const UZeroPay_GameInstance_r1* GI = World->GetGameInstance<UZeroPay_GameInstance_r1>();
	if (GI && !GI->ActiveLobbyMap.IsEmpty() && Package == GI->ActiveLobbyMap)
	{
		return true;
	}
	const int64 WorldModID = ZeroPayLifecycle::ModIDFromPackage(Package);
	if (WorldModID > 0)
	{
		return (GI && GI->SessionLobbyModID == WorldModID) || IsLobbyMod(WorldModID);
	}
	return ZeroPayLifecycle::IsStandardLobbyWorld(World);
}

bool UZeroPay_ModLifecycleLibrary::IsMatchLevel(const UWorld* World)
{
	return World && UZeroPay_PakEngineLibrary::IsUGCLevel(World) && !IsSessionLobbyWorld(World);
}

/* >>> Lobby selection <<< */

bool UZeroPay_ModLifecycleLibrary::SelectLobby(const UObject* WorldContextObject, int64 LobbyModID, const FString& Source, FString& OutMessage)
{
	UZeroPay_GameInstance_r1* GI = GetZeroPayGameInstance(WorldContextObject);
	if (!GI)
	{
		OutMessage = TEXT("No ZeroPay game instance");
		return false;
	}
	LobbyModID = FMath::Max<int64>(LobbyModID, 0);
	if ((GI->LobbyState == EZeroPayLobbyState::Active || GI->LobbyState == EZeroPayLobbyState::Activating) && LobbyModID != GI->SelectedLobbyModID)
	{
		OutMessage = TEXT("A lobby is already selected for this session; a different lobby is used from the next server start (or hosted session).");
		return false;
	}
	GI->SelectedLobbyModID = LobbyModID;
	GI->SelectedLobbySource = Source;
	if (GI->LobbyState != EZeroPayLobbyState::Active && GI->LobbyState != EZeroPayLobbyState::Activating)
	{
		GI->LobbyState = EZeroPayLobbyState::Standard;
		GI->bLobbyActivationAttempted = false;
		GI->LastLobbyError.Reset();
	}
	OutMessage = LobbyModID == 0 ? TEXT("Standard ZeroPay lobby selected") : FString::Printf(TEXT("Lobby mod UGC%lld selected"), LobbyModID);
	ZeroPayLifecycle::Report(FString::Printf(TEXT("[Lobby] %s (%s)"), *OutMessage, *Source), false);
	return true;
}

int64 UZeroPay_ModLifecycleLibrary::GetSelectedLobbyModID(const UObject* WorldContextObject)
{
	const UZeroPay_GameInstance_r1* GI = GetZeroPayGameInstance(WorldContextObject);
	return GI ? GI->SelectedLobbyModID : 0;
}

TArray<int64> UZeroPay_ModLifecycleLibrary::GetInstalledLobbyMods(TArray<FString>& OutNames)
{
	TArray<int64> Result;
	OutNames.Reset();
	TArray<FString> Folders;
	IFileManager::Get().FindFiles(Folders, *(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Mods")) / TEXT("*")), false, true);
	Folders.Sort();
	for (const FString& Folder : Folders)
	{
		if (!Folder.IsNumeric())
		{
			continue;
		}
		const int64 ModID = FCString::Strtoi64(*Folder, nullptr, 10);
		int64 FileID = 0, Date = 0, Flags = 0;
		FString Version;
		if (UZeroPay_ModEngine::ReadModStateVersionInfo(ModID, FileID, Date, Version, Flags)
			&& (Flags & (1LL << static_cast<int32>(EUGCTagCategory::Lobby))) != 0)
		{
			FString Name, Summary, Author;
			int64 F = 0, D = 0, S = 0, R = 0, C = 0;
			TArray<FString> Meta;
			UZeroPay_ModEngine::ReadModStateFile(ModID, Name, F, D, S, Summary, Author, R, C, Meta);
			Result.Add(ModID);
			OutNames.Add(Name.IsEmpty() ? FString::Printf(TEXT("UGC%lld"), ModID) : Name);
		}
	}
	return Result;
}

bool UZeroPay_ModLifecycleLibrary::IsLobbyMod(int64 ModID)
{
	if (ModID <= 0)
	{
		return false;
	}
	int64 FileID = 0, Date = 0, Flags = 0;
	FString Version;
	if (UZeroPay_ModEngine::ReadModStateVersionInfo(ModID, FileID, Date, Version, Flags)
		&& (Flags & (1LL << static_cast<int32>(EUGCTagCategory::Lobby))) != 0)
	{
		return true;
	}
	if (UZeroPay_PakEngine::Get()->IsModMounted(ModID))
	{
		const UZeroPayMod_DefinitionDataAsset* Definition = LoadModDefinition(ModID);
		return Definition && AZeroPay_UGCSupportUtils::HasTagCategory(Definition->Definition.ModCategoryFlags, EUGCTagCategory::Lobby);
	}
	return false;
}

void UZeroPay_ModLifecycleLibrary::AdvertiseLobbyContent(UWorld* World)
{
	UZeroPay_GameInstance_r1* GI = World ? World->GetGameInstance<UZeroPay_GameInstance_r1>() : nullptr;
	if (!GI)
	{
		return;
	}

	// Advertise the lobby content in the session (late joiners mount it with the match content)
	if (GI->LobbyState == EZeroPayLobbyState::Active && GI->ActiveLobbyModIDs.Num() > 0)
	{
		TArray<TPair<int64, FString>> Existing;
		ReadModInfoProperty(GI, ZeroPayLifecycle::GameInstanceModIDsProperty, Existing);
		for (const TPair<int64, FString>& Entry : Existing)
		{
			if (GI->ActiveLobbyModIDs.Contains(Entry.Key) && !Entry.Value.IsEmpty())
			{
				GI->LobbyModNames.Add(Entry.Key, Entry.Value);
			}
		}
		TArray<TPair<int64, FString>> Add;
		for (const int64 ModID : GI->ActiveLobbyModIDs)
		{
			const FString* Name = GI->LobbyModNames.Find(ModID);
			Add.Emplace(ModID, Name ? *Name : FString::Printf(TEXT("UGC%lld"), ModID));
		}
		AppendModInfoProperty(GI, ZeroPayLifecycle::GameInstanceModIDsProperty, Add);
	}
}

void UZeroPay_ModLifecycleLibrary::HandleServerLevelInitialised(AActor* ServerLogic)
{
	UWorld* World = ServerLogic ? ServerLogic->GetWorld() : nullptr;
	UZeroPay_GameInstance_r1* GI = World ? World->GetGameInstance<UZeroPay_GameInstance_r1>() : nullptr;
	if (!GI)
	{
		return;
	}

	// Start the selected lobby, once per selection, from the standard lobby
	if (GI->SelectedLobbyModID > 0 && GI->LobbyState == EZeroPayLobbyState::Standard && !GI->bLobbyActivationAttempted
		&& ZeroPayLifecycle::IsStandardLobbyWorld(World))
	{
		GI->bLobbyActivationAttempted = true;
		GI->LobbyState = EZeroPayLobbyState::Activating;
		GI->LobbyActivationStartSeconds = FPlatformTime::Seconds();
		const int64 LobbyID = GI->SelectedLobbyModID;
		ZeroPayLifecycle::Report(FString::Printf(TEXT("[Lobby] Preparing the selected lobby mod UGC%lld (%s)"), LobbyID, *GI->SelectedLobbySource), false);

		TWeakObjectPtr<AActor> WeakLogic(ServerLogic);
		TWeakObjectPtr<UZeroPay_GameInstance_r1> WeakGI(GI);
		FTimerHandle Handle;
		World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([WeakLogic, WeakGI, LobbyID]()
		{
			UZeroPay_GameInstance_r1* LobbyGI = WeakGI.Get();
			if (!LobbyGI || LobbyGI->LobbyState != EZeroPayLobbyState::Activating)
			{
				return;
			}
			LobbyGI->bLobbyActivationCallPending = true;
			if (!ZeroPayLifecycle::CallExecuteLobbyMigration(WeakLogic.Get(), LobbyID, FString::Printf(TEXT("Lobby UGC%lld"), LobbyID)))
			{
				LobbyGI->bLobbyActivationCallPending = false;
				ZeroPayLifecycle::MarkLobbyFailed(LobbyGI, TEXT("the server logic could not start it (ExecuteLobbyMigration not found)."));
			}
		}), 1.0f, false);
	}
}

UComboBoxString* UZeroPay_ModLifecycleLibrary::CreateHostedLobbyChoice(UUserWidget* Menu, FVector2D Position, FVector2D Size)
{
	if (!Menu || !Menu->WidgetTree)
	{
		return nullptr;
	}
	UPanelWidget* Root = Cast<UPanelWidget>(Menu->GetRootWidget());
	if (!Root)
	{
		UE_LOG(LogZeroPay, Warning, TEXT("[Lobby] %s has no root panel, the hosted lobby choice is not shown"), *Menu->GetName());
		return nullptr;
	}
	UZeroPayHostedLobbyChoice* Choice = Menu->WidgetTree->ConstructWidget<UZeroPayHostedLobbyChoice>(UZeroPayHostedLobbyChoice::StaticClass(), TEXT("cbox_HostedLobby"));
	UPanelSlot* PanelSlot = Root->AddChild(Choice);
	if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(PanelSlot))
	{
		// Position is the offset from the bottom centre of the menu panel
		CanvasSlot->SetAnchors(FAnchors(0.5f, 1.0f));
		CanvasSlot->SetAlignment(FVector2D(0.5f, 1.0f));
		CanvasSlot->SetAutoSize(false);
		CanvasSlot->SetPosition(Position);
		CanvasSlot->SetSize(Size);
	}
	Choice->Populate();
	Choice->StartWatchingInstalledLobbies();
	return Choice;
}

bool UZeroPay_ModLifecycleLibrary::HostSelectedLobby(const UObject* WorldContextObject)
{
	UZeroPay_GameInstance_r1* GI = GetZeroPayGameInstance(WorldContextObject);
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	if (!GI || !World || GI->SelectedLobbyModID <= 0)
	{
		return false; // the standard lobby: the caller opens it
	}

	const int64 LobbyID = GI->SelectedLobbyModID;
	UZeroPay_PakEngine* Pak = UZeroPay_PakEngine::Get();
	TArray<int64> MountedHere;

	// A new hosted session: nothing of an earlier session or join attempt is advertised or acted on
	ClearTravelInformation(GI);
	ZeroPayLifecycle::ClearModInfoProperty(GI, ZeroPayLifecycle::GameInstanceModIDsProperty);
	GI->LobbyState = EZeroPayLobbyState::Activating;
	GI->bLobbyActivationAttempted = true;
	GI->LobbyModNames.Reset();

	// Nothing is opened on failure: what this call mounted or claimed is released, the lobby state is back to its
	// main menu values (the selection is kept), so hosting can be tried again at once
	auto Fail = [GI, Pak, LobbyID, &MountedHere](const FString& Reason)
	{
		Pak->ReleaseOwner(ZeroPayLifecycle::OwnerKey(GI, EZeroPayModContentRole::SelectedLobby));
		for (const int64 ModID : MountedHere)
		{
			if (!Pak->IsModOwned(ModID))
			{
				Pak->UnmountPak(UZeroPay_PakEngineLibrary::GetPakPath(ModID, UZeroPay_ModEngine::GetPlatform()));
			}
		}
		ZeroPayLifecycle::ClearModInfoProperty(GI, ZeroPayLifecycle::GameInstanceModIDsProperty);
		GI->LobbyState = EZeroPayLobbyState::Standard;
		GI->bLobbyActivationAttempted = false;
		GI->SessionLobbyModID = 0;
		GI->ActiveLobbyModIDs.Reset();
		GI->ActiveLobbyMap.Reset();
		GI->PendingHostedLobbyMap.Reset();
		GI->LastLobbyError = Reason;
		ZeroPayLifecycle::Report(FString::Printf(TEXT("[Lobby] The selected lobby mod UGC%lld could not be hosted: %s You are still in the main menu: choose another lobby, or the standard lobby, and host again."),
			LobbyID, *Reason), true);
		return true;
	};
	auto MountInstalled = [Pak, &MountedHere](int64 ModID, FString& OutError)
	{
		if (Pak->IsModMounted(ModID))
		{
			return true;
		}
		if (!Pak->MountModContent(ModID, OutError))
		{
			return false;
		}
		MountedHere.Add(ModID);
		return true;
	};

	if (!IsLobbyMod(LobbyID))
	{
		return Fail(TEXT("it is not installed as a lobby mod (only installed mods tagged Lobby can be hosted)."));
	}

	// The lobby and its whole dependency tree, resolved like a migration's (GetUnresolvedDependencies reads the
	// definitions of mounted mods only, so each newly mounted level of the tree is resolved in the next pass). All of
	// it must be installed: nothing is downloaded here.
	TArray<int64> IDs = { LobbyID };
	FString MountError;
	if (!MountInstalled(LobbyID, MountError))
	{
		return Fail(FString::Printf(TEXT("its files could not be mounted (%s)."), *MountError));
	}
	for (TArray<int64> Missing = GetUnresolvedDependencies(IDs, {}); Missing.Num() > 0; Missing = GetUnresolvedDependencies(IDs, {}))
	{
		for (const int64 DepID : Missing)
		{
			if (!MountInstalled(DepID, MountError))
			{
				return Fail(FString::Printf(TEXT("its dependency UGC%lld is not installed (%s). Install it from the Workshop first."), DepID, *MountError));
			}
			IDs.AddUnique(DepID);
		}
	}

	FString Reason;
	if (!ActivateSelectedLobby(WorldContextObject, GI, IDs, Reason))
	{
		return Fail(Reason);
	}
	if (!FPackageName::DoesPackageExist(GI->ActiveLobbyMap))
	{
		return Fail(FString::Printf(TEXT("its persistent level %s is not in the mod's files."), *GI->ActiveLobbyMap));
	}

	// Names for the session's mod list (AdvertiseLobbyContent; clients download by ID, the name is only shown)
	for (const int64 ModID : IDs)
	{
		FString Name, Summary, Author;
		int64 FileID = 0, Updated = 0, Size = 0, Ratings = 0, Category = 0;
		TArray<FString> Metadata;
		if (UZeroPay_ModEngine::ReadModStateFile(ModID, Name, FileID, Updated, Size, Summary, Author, Ratings, Category, Metadata) && !Name.IsEmpty())
		{
			GI->LobbyModNames.Add(ModID, Name);
		}
	}

	// HandlePostLoadMap / HandleTravelFailure check that this level, and a listen server, is what actually opens
	GI->PendingHostedLobbyMap = GI->ActiveLobbyMap;
	ZeroPayLifecycle::Report(FString::Printf(TEXT("[Lobby] Hosting the selected lobby mod UGC%lld directly (%s)"), LobbyID, *GI->ActiveLobbyMap), false);
	UGameplayStatics::OpenLevel(World, FName(*GI->ActiveLobbyMap), true, TEXT("listen"));
	return true;
}

bool UZeroPay_ModLifecycleLibrary::IsLobbyActivationInProgress(const UObject* WorldContextObject)
{
	// BPO_ModioEngine is a plain object created by the game instance: use its outer chain if it has no world
	const UZeroPay_GameInstance_r1* GI = GetZeroPayGameInstance(WorldContextObject);
	for (const UObject* Outer = WorldContextObject; !GI && Outer; Outer = Outer->GetOuter())
	{
		GI = Cast<UZeroPay_GameInstance_r1>(Outer);
	}
	return GI && GI->bContentTransitionIsLobby && GI->LobbyState == EZeroPayLobbyState::Activating;
}

bool UZeroPay_ModLifecycleLibrary::ActivateSelectedLobby(const UObject* WorldContextObject, UZeroPay_GameInstance_r1* GI, const TArray<int64>& IDs, FString& OutReason)
{
	OutReason.Reset();
	const int64 LobbyID = GI->SelectedLobbyModID;
	const UZeroPayMod_DefinitionDataAsset* Definition = LoadModDefinition(LobbyID);
	if (!Definition)
	{
		OutReason = FString::Printf(TEXT("UGC%lld has no ZeroPayDefinition."), LobbyID);
		return false;
	}
	if (!AZeroPay_UGCSupportUtils::HasTagCategory(Definition->Definition.ModCategoryFlags, EUGCTagCategory::Lobby))
	{
		OutReason = FString::Printf(TEXT("UGC%lld is not a lobby mod (its ZeroPayDefinition does not include the Lobby category)."), LobbyID);
		return false;
	}
	if (Definition->Definition.persistentlevel.IsNull())
	{
		OutReason = FString::Printf(TEXT("UGC%lld has no persistent level."), LobbyID);
		return false;
	}
	FString ClaimError;
	if (!ClaimModContent(WorldContextObject, IDs, EZeroPayModContentRole::SelectedLobby, ClaimError))
	{
		OutReason = FString::Printf(TEXT("its content could not be mounted (%s)."), *ClaimError);
		return false;
	}

	GI->LobbyState = EZeroPayLobbyState::Active;
	GI->SessionLobbyModID = LobbyID;
	GI->ActiveLobbyModIDs = IDs;
	GI->ActiveLobbyMap = Definition->Definition.persistentlevel.ToSoftObjectPath().GetLongPackageName();
	GI->LastLobbyError.Reset();

	TArray<FString> Versions;
	for (const int64 ModID : IDs)
	{
		Versions.Add(FString::Printf(TEXT("UGC%lld '%s'"), ModID, *GetInstalledVersion(ModID)));
	}
	ZeroPayLifecycle::Report(FString::Printf(TEXT("[Lobby] Selected lobby mod UGC%lld is active (%s); its content is pinned to: %s"),
		LobbyID, *GI->ActiveLobbyMap, *FString::Join(Versions, TEXT(", "))), false);
	return true;
}

void UZeroPayHostedLobbyChoice::Populate()
{
	OnSelectionChanged.RemoveDynamic(this, &UZeroPayHostedLobbyChoice::HandleLobbySelectionChanged);
	ClearOptions();
	LobbyModIDs.Reset();

	TArray<FString> Names;
	const TArray<int64> IDs = UZeroPay_ModLifecycleLibrary::GetInstalledLobbyMods(Names);
	ShownLobbyNames = Names;
	AddOption(TEXT("Lobby: Standard ZeroPay lobby"));
	LobbyModIDs.Add(0);
	for (int32 Index = 0; Index < IDs.Num(); ++Index)
	{
		AddOption(FString::Printf(TEXT("Lobby: %s"), Names.IsValidIndex(Index) && !Names[Index].IsEmpty() ? *Names[Index] : *FString::Printf(TEXT("UGC%lld"), IDs[Index])));
		LobbyModIDs.Add(IDs[Index]);
	}

	// Show the current selection; a selected lobby that is no longer installed falls back to the standard lobby
	const int64 Selected = UZeroPay_ModLifecycleLibrary::GetSelectedLobbyModID(this);
	const int32 SelectedIndex = FMath::Max(LobbyModIDs.IndexOfByKey(Selected), 0);
	SetSelectedIndex(SelectedIndex);
	if (LobbyModIDs[SelectedIndex] != Selected)
	{
		FString Message;
		UZeroPay_ModLifecycleLibrary::SelectLobby(this, 0, TEXT("HostedSession"), Message);
	}
	SetVisibility(IDs.Num() > 0 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	OnSelectionChanged.AddDynamic(this, &UZeroPayHostedLobbyChoice::HandleLobbySelectionChanged);
}

void UZeroPayHostedLobbyChoice::StartWatchingInstalledLobbies()
{
	// The installed-mods event of the game instance's mod engine (a Blueprint dispatcher, found by name)
	UZeroPay_GameInstance_r1* GI = UZeroPay_ModLifecycleLibrary::GetZeroPayGameInstance(this);
	const FObjectProperty* EngineProp = GI ? FindFProperty<FObjectProperty>(GI->GetClass(), TEXT("BPO_ModioEngine")) : nullptr;
	UObject* ModEngine = EngineProp ? EngineProp->GetObjectPropertyValue_InContainer(GI) : nullptr;
	const FMulticastDelegateProperty* ListChanged = ModEngine ? FindFProperty<FMulticastDelegateProperty>(ModEngine->GetClass(), TEXT("Client_ModListChange")) : nullptr;
	if (ListChanged && ListChanged->SignatureFunction && ListChanged->SignatureFunction->NumParms == 0)
	{
		FScriptDelegate Delegate;
		Delegate.BindUFunction(this, GET_FUNCTION_NAME_CHECKED(UZeroPayHostedLobbyChoice, RefreshIfInstalledLobbiesChanged));
		ListChanged->AddDelegate(MoveTemp(Delegate), ModEngine);
		return;
	}

	UWorld* World = GetWorld();
	if (!World || WatchTimer.IsValid())
	{
		return;
	}
	UE_LOG(LogZeroPay, Warning, TEXT("[Lobby] BPO_ModioEngine.Client_ModListChange not found: the hosted lobby choice checks the installed lobby mods every 3 s instead"));
	TWeakObjectPtr<UZeroPayHostedLobbyChoice> WeakThis(this);
	World->GetTimerManager().SetTimer(WatchTimer, FTimerDelegate::CreateLambda([WeakThis]()
	{
		if (UZeroPayHostedLobbyChoice* Choice = WeakThis.Get())
		{
			Choice->RefreshIfInstalledLobbiesChanged();
		}
	}), 3.0f, true);
}

void UZeroPayHostedLobbyChoice::RefreshIfInstalledLobbiesChanged()
{
	TArray<FString> Names;
	const TArray<int64> IDs = UZeroPay_ModLifecycleLibrary::GetInstalledLobbyMods(Names);
	TArray<int64> ShownIDs = LobbyModIDs;
	ShownIDs.Remove(0);
	if (IDs != ShownIDs || Names != ShownLobbyNames)
	{
		UE_LOG(LogZeroPay, Log, TEXT("[Lobby] Installed lobby mods changed (%d now): the hosted lobby choice is updated"), IDs.Num());
		Populate();
	}
}

void UZeroPayHostedLobbyChoice::HandleLobbySelectionChanged(FString SelectedItem, ESelectInfo::Type SelectionType)
{
	const int32 Index = GetSelectedIndex();
	if (!LobbyModIDs.IsValidIndex(Index))
	{
		return;
	}
	FString Message;
	UZeroPay_ModLifecycleLibrary::SelectLobby(this, LobbyModIDs[Index], TEXT("HostedSession"), Message);
}

UZeroPayMod_SubscribedMod* UZeroPay_ModLifecycleLibrary::FindInstalledMod(UObject* Outer, int64 ModID)
{
	if (ModID <= 0)
	{
		return nullptr;
	}
	for (UZeroPayMod_SubscribedMod* Mod : UZeroPay_ModEngine::InitInstalledMods(Outer ? Outer : GetTransientPackage()))
	{
		if (Mod && Mod->mod_id == ModID)
		{
			return Mod;
		}
	}
	return nullptr;
}

FZeroPaySimpleMeta UZeroPay_ModLifecycleLibrary::ApplyConfigOptionValue(const FZeroPaySimpleMeta& Option, const TArray<FZeroPay_GameMode_ConfigOption>& Values)
{
	FZeroPaySimpleMeta Result = Option;
	for (const FZeroPay_GameMode_ConfigOption& Value : Values)
	{
		if (Value.VariableName.ToString().Equals(Option.Name, ESearchCase::IgnoreCase))
		{
			Result.DefaultValue = Value.Value;
			break;
		}
	}
	return Result;
}

bool UZeroPay_ModLifecycleLibrary::ConfigOptionsMatch(const TArray<FZeroPaySimpleMeta>& Shown, const TArray<FZeroPay_GameMode_ConfigOption>& Values)
{
	for (const FZeroPay_GameMode_ConfigOption& Value : Values)
	{
		const FZeroPaySimpleMeta* Option = Shown.FindByPredicate([&Value](const FZeroPaySimpleMeta& Meta)
		{
			return Meta.Name.Equals(Value.VariableName.ToString(), ESearchCase::IgnoreCase);
		});
		if (!Option || !Option->DefaultValue.Equals(Value.Value, ESearchCase::IgnoreCase))
		{
			return false;
		}
	}
	return true;
}
