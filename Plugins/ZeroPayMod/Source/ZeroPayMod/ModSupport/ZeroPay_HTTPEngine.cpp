// (c) Ginger Ninja Games Ltd

#include "ZeroPay_HTTPEngine.h"
#include "ZeroPay_ModEngine.h"
#include "Support/ZeroPay_UGCSupportUtils.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Http.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

// ZeroPay diagnostics (UE 5.9 migration, 2026-12-15): log why a mod.io request failed. Logging only, behaviour unchanged.
// Never logs the URL (it carries the API key or a download hash), headers or the raw body: only IDs parsed from the
// URL path, transport result, HTTP status, byte count and the mod.io error code/error_ref/message fields.
namespace ZeroPayModioDiagnostics
{
    static int64 ExtractPathId(const FString& URL, const TCHAR* Segment)
    {
        const int32 Index = URL.Find(Segment, ESearchCase::IgnoreCase);
        if (Index == INDEX_NONE)
            return 0;
        int64 Value = 0;
        for (int32 i = Index + FCString::Strlen(Segment); i < URL.Len() && FChar::IsDigit(URL[i]); ++i)
            Value = Value * 10 + (URL[i] - TEXT('0'));
        return Value;
    }

    static void LogRequestFailure(const TCHAR* Context, FHttpRequestPtr Request, FHttpResponsePtr Response, bool bConnectedSuccessfully)
    {
        const FString URL = Request.IsValid() ? Request->GetURL() : FString();
        const int64 ModID = ExtractPathId(URL, TEXT("/mods/"));
        const int64 FileID = ExtractPathId(URL, TEXT("/files/"));
        const TCHAR* FailureReason = Request.IsValid() ? LexToString(Request->GetFailureReason()) : TEXT("NoRequest");

        int32 StatusCode = 0;
        int64 ReceivedBytes = 0;
        FString ContentType;
        FString ModioError = TEXT("none");
        if (Response.IsValid())
        {
            StatusCode = Response->GetResponseCode();
            ReceivedBytes = Response->GetContent().Num();
            ContentType = Response->GetContentType().Left(64);

            // Only attempt to parse small JSON error bodies (mod.io errors are < 1 KB)
            if (ReceivedBytes > 0 && ReceivedBytes < 4096 && ContentType.Contains(TEXT("json")))
            {
                TSharedPtr<FJsonObject> Json;
                const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Response->GetContentAsString());
                const TSharedPtr<FJsonObject>* ErrorObject = nullptr;
                if (FJsonSerializer::Deserialize(Reader, Json) && Json.IsValid() && Json->TryGetObjectField(TEXT("error"), ErrorObject))
                {
                    int32 Code = 0, ErrorRef = 0;
                    FString Message;
                    (*ErrorObject)->TryGetNumberField(TEXT("code"), Code);
                    (*ErrorObject)->TryGetNumberField(TEXT("error_ref"), ErrorRef);
                    (*ErrorObject)->TryGetStringField(TEXT("message"), Message);
                    // Drop anything after a URL so no link (and its query) is logged, and bound the length
                    const int32 UrlStart = Message.Find(TEXT("http"), ESearchCase::IgnoreCase);
                    if (UrlStart != INDEX_NONE)
                        Message = Message.Left(UrlStart) + TEXT("<url removed>");
                    ModioError = FString::Printf(TEXT("code=%d error_ref=%d message=\"%s\""), Code, ErrorRef, *Message.Left(160));
                }
            }
        }

        UE_LOG(LogTemp, Error, TEXT("[ZeroPay mod.io] %s failed: mod=%lld file=%lld transport=%s failure_reason=%s http_status=%d content_type=%s received_bytes=%lld modio_error={%s}"),
            Context, ModID, FileID, bConnectedSuccessfully ? TEXT("ok") : TEXT("failed"), FailureReason, StatusCode,
            ContentType.IsEmpty() ? TEXT("-") : *ContentType, ReceivedBytes, *ModioError);
    }
}

/*******************************************************************************************************************************/
/*                                    >>> GetFiles - Pulls the .PAK file information for a mod <<<                             */
/*******************************************************************************************************************************/

UZeroPayModAsync_GetModioFile* UZeroPayModAsync_GetModioFile::GetModioFilesAsync(int64 ModID, FModioPlatform Platform)
{
    UZeroPayModAsync_GetModioFile* Node = NewObject<UZeroPayModAsync_GetModioFile>();
    Node->StartModioGetFilesRequest(ModID, Platform);
    return Node;
}

void UZeroPayModAsync_GetModioFile::StartModioGetFilesRequest(int64 ModID, FModioPlatform Platform)
{
    RequestedModID = ModID;
    RequestedPlatform = Platform;
    FHttpModule* Http = &FHttpModule::Get();
    TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = Http->CreateRequest();

    Request->OnProcessRequestComplete().BindLambda([this](FHttpRequestPtr Req, FHttpResponsePtr Res, bool bSuccess)
        {

#if WITH_EDITOR
            /* If we're dying, ignore */
            if (IsEngineExitRequested() || GExitPurge)
                return;

            if (GEditor && !GEditor->PlayWorld)
                return;

            if (!IsValid(this))
                return;
#endif

            if (!bSuccess || !Res.IsValid() || !EHttpResponseCodes::IsOk(Res->GetResponseCode()))
                ZeroPayModioDiagnostics::LogRequestFailure(TEXT("GetModioFiles"), Req, Res, bSuccess); // ZeroPay diagnostics only

            if (bSuccess && Res.IsValid())
            {
                ParseModioFilesJSON(Res->GetContentAsString());
            }
            else
            {
                // Failed
                HandleRequestCompleted(false, TEXT("HTTP Request to mod.io failed"), TEXT(""), 0, 0, 0, TEXT(""));
            }
        });

    FString URL = FString::Printf(TEXT("https://g-%s.modapi.io/v1/games/%s/mods/%lld/files?api_key=%s&_sort=-id&_limit=20"), *FGameID, *FGameID, ModID, *ZeroPayModIO::GetApiKey());
    Request->SetURL(URL);
    switch (Platform)
    {
    case FModioPlatform::ModIOPlatform_Windows: Request->SetHeader(TEXT("X-Modio-Platform"), TEXT("windows")); break;
    case FModioPlatform::ModIOPlatform_Android: Request->SetHeader(TEXT("X-Modio-Platform"), TEXT("android")); break;
    case FModioPlatform::ModIOPlatform_LinuxServer: Request->SetHeader(TEXT("X-Modio-Platform"), TEXT("linux")); break;
    default: break;
    }

    Request->SetVerb("GET");
    Request->ProcessRequest();
}

void UZeroPayModAsync_GetModioFile::ParseModioFilesJSON(FString ResponseString)
{
    // Parse the JSON string
    TSharedPtr<FJsonObject> JsonObject;
    TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ResponseString);

    if (FJsonSerializer::Deserialize(Reader, JsonObject) && JsonObject.IsValid())
    {
        // Extract "data" array
        const TArray<TSharedPtr<FJsonValue>>* DataArray;
        if (JsonObject->TryGetArrayField(TEXT("data"), DataArray) && DataArray->Num() > 0)
        {
            // ZeroPay (2026-12-27 review): with platform filtering (enabled for this game) and the X-Modio-Platform
            // header, mod.io returns only the file that is live for that platform (checked against the mod's
            // platforms[].modfile_live). The newest-first sort and this check make sure a file for another platform,
            // or one not approved for this one, is never used should that change: such a lookup fails instead.
            const TCHAR* PlatformName = RequestedPlatform == FModioPlatform::ModIOPlatform_Android ? TEXT("android")
                : RequestedPlatform == FModioPlatform::ModIOPlatform_LinuxServer ? TEXT("linux") : TEXT("windows");
            TSharedPtr<FJsonObject> FirstDataObject;
            for (const TSharedPtr<FJsonValue>& Value : *DataArray)
            {
                const TSharedPtr<FJsonObject> File = Value.IsValid() ? Value->AsObject() : nullptr;
                const TArray<TSharedPtr<FJsonValue>>* Platforms = nullptr;
                if (!File.IsValid() || !File->TryGetArrayField(TEXT("platforms"), Platforms))
                {
                    continue;
                }
                for (const TSharedPtr<FJsonValue>& PlatformValue : *Platforms)
                {
                    const TSharedPtr<FJsonObject> Entry = PlatformValue.IsValid() ? PlatformValue->AsObject() : nullptr;
                    FString Name;
                    int32 Status = -1;
                    if (Entry.IsValid() && Entry->TryGetStringField(TEXT("platform"), Name) && Entry->TryGetNumberField(TEXT("status"), Status)
                        && Name.Equals(PlatformName, ESearchCase::IgnoreCase) && Status == 1 /* approved */)
                    {
                        FirstDataObject = File;
                        break;
                    }
                }
                if (FirstDataObject.IsValid())
                {
                    break;
                }
            }

            if (!FirstDataObject.IsValid())
            {
                HandleRequestCompleted(false, FString::Printf(TEXT("mod.io has no file approved for %s for this mod"), PlatformName), TEXT(""), 0, 0, 0, TEXT(""));
            }
            else
            {
                // Extract "id"
                FString DataString;
                int64 FileID = 0;
                if (FirstDataObject->TryGetStringField(TEXT("id"), DataString))
                    FileID = FCString::Strtoui64(*DataString, nullptr, 10);

                // Extract "data_updated"
                int64 DateUpdated = 0;
                if (FirstDataObject->TryGetStringField(TEXT("date_updated"), DataString))
                    DateUpdated = FCString::Strtoui64(*DataString, nullptr, 10);

                // Extract "filename"
                FString Filename = FirstDataObject->GetStringField(TEXT("filename"));

                // ZeroPay: release tag ("version") and upload time, for version pinning (may be absent or null)
                ParsedVersion.Reset();
                FirstDataObject->TryGetStringField(TEXT("version"), ParsedVersion);
                ParsedDateAdded = 0;
                if (FirstDataObject->TryGetStringField(TEXT("date_added"), DataString))
                    ParsedDateAdded = FCString::Strtoui64(*DataString, nullptr, 10);

                // Uncompress size
                int64 UncompressedSize = 0;
                if (FirstDataObject->TryGetStringField(TEXT("filesize_uncompressed"), DataString))
                    UncompressedSize = FCString::Strtoui64(*DataString, nullptr, 10);

                // Extract "download" object and then "binary_url"
                TSharedPtr<FJsonObject> DownloadObject = FirstDataObject->GetObjectField(TEXT("download"));
                FString BinaryURL = DownloadObject->GetStringField(TEXT("binary_url"));

                HandleRequestCompleted(true, TEXT(""), Filename, FileID, DateUpdated, UncompressedSize, BinaryURL);

            }
        }
        else
        {
            /* Extract the error */
            if (JsonObject->HasField(TEXT("error")))
            {
                TSharedPtr<FJsonObject> ErrorObject = JsonObject->GetObjectField(TEXT("error"));

                // Extract fields
                int32 ErrorCode = ErrorObject->GetIntegerField(TEXT("code"));
                int32 ErrorRef = ErrorObject->GetIntegerField(TEXT("error_ref"));
                FString ErrorMessage = ErrorObject->GetStringField(TEXT("message"));

                // Build the error string
                FString ErrorString = FString::Printf(TEXT("Error Code: %d | Ref: %d | Message: %s"), ErrorCode, ErrorRef, *ErrorMessage);

                HandleRequestCompleted(false, *ErrorString, TEXT(""), 0, 0, 0, TEXT(""));
            }
            else
            {
                HandleRequestCompleted(false, TEXT("Received unknown response from mod.io server"), TEXT(""), 0, 0, 0, TEXT(""));
            }
        }
    }
    else
    {
        HandleRequestCompleted(false, TEXT("Received bad JSON from mod.io server"), TEXT(""), 0, 0, 0, TEXT(""));
    }
}

void UZeroPayModAsync_GetModioFile::HandleRequestCompleted(bool bSuccess, const FString& Message, const FString& Filename, int64 FileID, int64 DateUpdated, int64 UncompressedSize, const FString& BinaryURL)
{
    UZeroPayMod_GetFilesResult* Result = NewObject<UZeroPayMod_GetFilesResult>();
    Result->message = Message;
    Result->filename = Filename;
    Result->file_id = FileID;
    Result->date_updated = DateUpdated;
    Result->UncompressedSize = UncompressedSize;
    Result->binaryurl = BinaryURL;
    Result->version = bSuccess ? ParsedVersion : FString();
    Result->date_added = bSuccess ? ParsedDateAdded : 0;

    // ZeroPay: remember what mod.io reported, so the state.json written for this download records its file id/version
    if (bSuccess && RequestedModID > 0)
    {
        UZeroPay_ModEngine::RecordRemoteFileInfo(RequestedModID, RequestedPlatform, FileID, DateUpdated, Result->version);
    }

    if (bSuccess)
    {
        OnSuccess.Broadcast(Result);
    }
    else
    {
        OnFailure.Broadcast(Result);
    }
}



/*******************************************************************************************************************************/
/*                                        >>> GetModInfo - Pulls common info about the mod <<<                                 */
/*******************************************************************************************************************************/

UZeroPayModAsync_GetModioModInfo* UZeroPayModAsync_GetModioModInfo::GetModioModInfoAsync(int64 ModID)
{
    UZeroPayModAsync_GetModioModInfo* Node = NewObject<UZeroPayModAsync_GetModioModInfo>();
    Node->StartModioGetModInfoRequest(ModID);
    return Node;
}

void UZeroPayModAsync_GetModioModInfo::StartModioGetModInfoRequest(int64 ModID)
{
    FHttpModule* Http = &FHttpModule::Get();
    TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = Http->CreateRequest();

    Request->OnProcessRequestComplete().BindLambda([this](FHttpRequestPtr Req, FHttpResponsePtr Res, bool bSuccess)
        {
#if WITH_EDITOR
            /* If we're dying, ignore */
            if (IsEngineExitRequested() || GExitPurge)
                return;

            if (GEditor && !GEditor->PlayWorld)
                return;

            if (!IsValid(this))
                return;
#endif

            if (!bSuccess || !Res.IsValid() || !EHttpResponseCodes::IsOk(Res->GetResponseCode()))
                ZeroPayModioDiagnostics::LogRequestFailure(TEXT("GetModioModInfo"), Req, Res, bSuccess); // ZeroPay diagnostics only

            if (bSuccess && Res.IsValid())
            {
                ParseModioModInfoJSON(Res->GetContentAsString());
            }
            else
            {
                // Failed
                HandleRequestCompleted(false, TEXT("HTTP Request to mod.io failed"), 0, TEXT(""), TEXT(""), TEXT(""), TEXT(""), TArray<FString>(), TArray<FString>(), 0.0f, 0, 0, TEXT(""));
            }
        });

    FString URL = FString::Printf(TEXT("https://g-%s.modapi.io/v1/games/%s/mods/%lld/?api_key=%s&_limit=1"), *FGameID, *FGameID, ModID, *ZeroPayModIO::GetApiKey());
    Request->SetURL(URL);

    Request->SetVerb("GET");
    Request->ProcessRequest();
}

void UZeroPayModAsync_GetModioModInfo::ParseModioModInfoJSON(const FString ResponseString)
{
    // Parse the JSON string
    TSharedPtr<FJsonObject> JsonObject;
    TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ResponseString);

    if (FJsonSerializer::Deserialize(Reader, JsonObject) && JsonObject.IsValid())
    {
        int64 ModID = JsonObject->GetIntegerField(TEXT("id"));
        FString Username;
        if (JsonObject->HasTypedField<EJson::Object>(TEXT("submitted_by")))
        {
            TSharedPtr<FJsonObject> SubmittedBy = JsonObject->GetObjectField(TEXT("submitted_by"));
            Username = SubmittedBy->GetStringField(TEXT("username"));
        }

        FString Name = JsonObject->GetStringField(TEXT("name"));
        FString Summary = JsonObject->GetStringField(TEXT("summary"));

        // Logo thumbnail
        FString ThumbURL;
        if (JsonObject->HasTypedField<EJson::Object>(TEXT("logo")))
        {
            TSharedPtr<FJsonObject> LogoObject = JsonObject->GetObjectField(TEXT("logo"));
            ThumbURL = LogoObject->GetStringField(TEXT("thumb_640x360"));
        }

        // Tags array
        TArray<FString> TagNames;
        const TArray<TSharedPtr<FJsonValue>>* TagsArray;
        if (JsonObject->TryGetArrayField(TEXT("tags"), TagsArray))
        {
            for (const TSharedPtr<FJsonValue>& TagValue : *TagsArray)
            {
                if (TagValue->Type == EJson::Object)
                {
                    TSharedPtr<FJsonObject> TagObject = TagValue->AsObject();
                    if (TagObject.IsValid() && TagObject->HasField(TEXT("name")))
                    {
                        TagNames.Add(TagObject->GetStringField(TEXT("name")));
                    }
                }
            }
        }

        // NEW: metadata_kvp -> collect only "metavalue"
        TArray<FString> MetaValues;
        const TArray<TSharedPtr<FJsonValue>>* MetadataArray;
        if (JsonObject->TryGetArrayField(TEXT("metadata_kvp"), MetadataArray))
        {
            for (const TSharedPtr<FJsonValue>& MetaEntry : *MetadataArray)
            {
                if (MetaEntry->Type == EJson::Object)
                {
                    TSharedPtr<FJsonObject> MetaObj = MetaEntry->AsObject();
                    if (MetaObj.IsValid())
                    {
                        FString Value;
                        // Only care about "metavalue"
                        if (MetaObj->TryGetStringField(TEXT("metavalue"), Value))
                        {
                            MetaValues.Add(Value);
                        }
                    }
                }
            }
        }

        // Rating
        float RatingsPercentage = 0.0f;
        if (JsonObject->HasTypedField<EJson::Object>(TEXT("stats")))
        {
            TSharedPtr<FJsonObject> StatsObject = JsonObject->GetObjectField(TEXT("stats"));
            RatingsPercentage = StatsObject->GetNumberField(TEXT("ratings_percentage_positive"));
        }

        // Modfile info
        int64 Filesize = 0;
        int64 FilesizeUncompressed = 0;
        FString BinaryURL;
        if (JsonObject->HasTypedField<EJson::Object>(TEXT("modfile")))
        {
            TSharedPtr<FJsonObject> ModfileObject = JsonObject->GetObjectField(TEXT("modfile"));

            Filesize = ModfileObject->GetIntegerField(TEXT("filesize"));
            FilesizeUncompressed = ModfileObject->GetIntegerField(TEXT("filesize_uncompressed"));

            if (ModfileObject->HasTypedField<EJson::Object>(TEXT("download")))
            {
                TSharedPtr<FJsonObject> DownloadObject = ModfileObject->GetObjectField(TEXT("download"));
                BinaryURL = DownloadObject->GetStringField(TEXT("binary_url"));
            }
        }

        // Now pass everything to your handler (added MetaValues)
        HandleRequestCompleted(true, TEXT(""), ModID, Username, Name, Summary, ThumbURL, TagNames, MetaValues, RatingsPercentage, Filesize, FilesizeUncompressed, BinaryURL);
    }
    else
    {
        HandleRequestCompleted(
            false,
            TEXT("Received invalid JSON from mod.io server"), 0, TEXT(""), TEXT(""), TEXT(""), TEXT(""), TArray<FString>(), TArray<FString>(), 0.0f, 0, 0, TEXT("")
        );
    }
}

void UZeroPayModAsync_GetModioModInfo::HandleRequestCompleted(bool bSuccess, const FString& ErrorMessage, int64 ModID, const FString& Username, const FString& Name, const FString& Summary, const FString& ThumbURL, const TArray<FString>& TagNames, const TArray<FString>& MetaValues, float RatingsPercentage, int64 Filesize, int64 FilesizeUncompressed, const FString& BinaryURL)
{
    UZeroPayMod_GetModInfoResult* Result = NewObject<UZeroPayMod_GetModInfoResult>();
    Result->message = ErrorMessage;
    Result->mod_id = ModID;
    Result->display_name = Name;
    Result->summary = Summary;
    Result->author = Username;
    Result->ratings = static_cast<int64>(RatingsPercentage);
    Result->category = TagNames.Num() > 0 ? static_cast<int64>(FCrc::StrCrc32(*TagNames[0])) : 0; // Optional: hash first tag name
    Result->download_size = FilesizeUncompressed;
    Result->file_size = Filesize;
    Result->binaryurl = BinaryURL;
    Result->logourl = ThumbURL;
    Result->metadata_values = MetaValues;
    Result->tag_names = TagNames;
    Result->category_flags = AZeroPay_UGCSupportUtils::BuildModCategoryFlagsFromTagNames(TagNames);

    if (!OnSuccess.IsBound() || !OnFailure.IsBound())
        return;

    if (bSuccess)
    {
        OnSuccess.Broadcast(Result);
    }
    else
    {
        OnFailure.Broadcast(Result);
    }
}



/*******************************************************************************************************************************/
/*                                >>> Download Mod - Actually grabs the compress zip from mod.io <<<                           */
/*******************************************************************************************************************************/

UZeroPayMod_AsyncHttpDownload* UZeroPayMod_AsyncHttpDownload::DownloadFile(FString URL)
{
    UZeroPayMod_AsyncHttpDownload* Downloader = NewObject<UZeroPayMod_AsyncHttpDownload>();
    Downloader->StartDownload(URL);
    return Downloader;
}

void UZeroPayMod_AsyncHttpDownload::StartDownload(FString URL)
{
    FHttpModule* Http = &FHttpModule::Get();
    TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = Http->CreateRequest();
    TWeakObjectPtr<UBlueprintAsyncActionBase> WeakActor = this;

    // Bind progress (we'll extract content length in OnHeaderReceived)
    Request->OnRequestProgress64().BindLambda([this, WeakActor](FHttpRequestPtr Request, uint64 BytesSent, uint64 BytesReceived)
        {
            if (TotalContentLength == 0 && Request->GetResponse().IsValid())
            {
                TotalContentLength = Request->GetResponse()->GetContentLength();
            }
            /* in PIE, we can be killed - check before trying to do logic.. */
            if (WeakActor.IsValid())
                HandleProgress(BytesReceived, TotalContentLength);
        });

    // Bind completion
    Request->OnProcessRequestComplete().BindLambda([this](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
        {
            bool bSuccess = bWasSuccessful && Response.IsValid() && EHttpResponseCodes::IsOk(Response->GetResponseCode());

            if (bSuccess)
            {
                FString SavePath = FPaths::ProjectSavedDir() / TEXT("DownloadedFile.zip");
                FFileHelper::SaveArrayToFile(Response->GetContent(), *SavePath);
                UE_LOG(LogTemp, Log, TEXT("Download saved to: %s"), *SavePath);
            }
            else
            {
                UE_LOG(LogTemp, Error, TEXT("Download failed."));
                ZeroPayModioDiagnostics::LogRequestFailure(TEXT("DownloadFile"), Request, Response, bWasSuccessful); // ZeroPay diagnostics only
            }

            HandleResponse(bSuccess);
        });

    Request->SetURL(URL);
    Request->SetVerb(TEXT("GET"));
    Request->ProcessRequest();
}

void UZeroPayMod_AsyncHttpDownload::HandleProgress(int32 BytesReceived, int32 BytesTotal)
{
    OnProgress.Broadcast(BytesReceived, BytesTotal);
}

void UZeroPayMod_AsyncHttpDownload::HandleResponse(bool bWasSuccessful)
{
    OnFinish.Broadcast(bWasSuccessful);
}
