// (c) Ginger Ninja Games Ltd

#include "ModSupport/ZeroPay_ModGlobal.h"
#include "Misc/ConfigCacheIni.h"

namespace ZeroPayModIO
{
	const FString& GetApiKey()
	{
		static FString CachedApiKey;
		static bool bReportedMissing = false;
		if (CachedApiKey.IsEmpty() && GConfig)
		{
			GConfig->GetString(TEXT("ZeroPay.ModIO"), TEXT("ApiKey"), CachedApiKey, GEngineIni);
			CachedApiKey.TrimStartAndEndInline();
			if (CachedApiKey.IsEmpty() && !bReportedMissing)
			{
				bReportedMissing = true;
				UE_LOG(LogTemp, Error, TEXT("[ZeroPay mod.io] No mod.io API key configured ([ZeroPay.ModIO] ApiKey in Config/GeneratedEngine.ini). mod.io requests will fail. See Docs/Credentials.md."));
			}
		}
		return CachedApiKey;
	}
}
