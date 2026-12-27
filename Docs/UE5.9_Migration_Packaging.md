# ZeroPayVR – UE 5.9 toolchains, packaging scripts and migration status

This is the reference for reproducing the validated UE 5.9 builds. Permanent rules are in
`UE5.9_Migration_ProjectRules.md`, third-party restoration in `UE5.9_Migration_ThirdParty.md`, and open issues in
`UE5.9_Migration_TechnicalDebt.md`.

## 1. Migration status (2026-12-16)

The UE 5.5.4 → UE 5.9 migration is complete and validated on every shipping platform. The final packages (rebuilt
2026-12-16 evening with the restored plugin customisations) passed runtime regression testing; see §6.

| Platform | Build | Runtime validation |
|---|---|---|
| Windows desktop and PCVR (Win64, Development) | Passed: UAT exit 0, 0 cook errors (2026-12-15) | Passed: Steam auth, gameplay, mod.io subscribe/download |
| Linux dedicated server (`ZeroPayVRServer`, Development) | Passed: UAT exit 0, 0 cook errors (2026-12-16) | Passed: runs on the Ubuntu VM; Windows and Quest clients connect |
| Native Quest 3 (Android ARM64, ASTC, Development) | Passed: UAT exit 0, 0 cook errors (2026-12-16) | Passed: Meta entitlement → EOS login, Linux server join, Quest microphone heard on Windows |

The detailed results table is in `UE5.9_Migration_TechnicalDebt.md` ("UE 5.9 runtime validation results").

**Closed 2026-12-21.** The migration and the Quest GPU hang investigation are closed. Engine modifications in use:
E59-1, E59-2, E59-4 (`UnrealEngine_Customisations.md` §2a). Quest 3 standalone runs at 1x MSAA as a workaround
(§3.1); the original TDM mod was played successfully on the final Quest package of 2026-12-21 (§6). Everything still
open is in `UE5.9_Migration_TechnicalDebt.md`.

## 2. Required toolchains

| Component | Version / location | Used for |
|---|---|---|
| Unreal Engine | 5.9.0 source build at `X:\UE5.9` | All |
| Visual Studio | 2022 Community, MSVC 14.44 (14.38 also installed), Windows SDK 10.0.26100 | Win64, editor, tools |
| Linux cross toolchain | `v26_clang-20.1.8-rockylinux8` at `X:\UnrealToolchains\v26_clang-20.1.8-rockylinux8` (`LINUX_MULTIARCH_ROOT`) | Linux server |
| Android NDK | r27c (`27.2.12479018`; UE 5.9 accepts r27c–r29), `NDKROOT` | Quest |
| Android SDK | `C:\Users\james\AppData\Local\Android\Sdk` (`ANDROID_HOME`), platform/build-tools 36 (`compileSdk` 36) | Quest |
| Java | JDK 21 at `X:\UnrealToolchains\Java21` (`JAVA_HOME`) | Quest (Gradle) |
| Gradle | 8.13 wrapper bundled with UE 5.9 | Quest |

Verify the Android SDK with `X:\UE5.9\Engine\Build\BatchFiles\RunUAT.bat Turnkey -command=VerifySdk -platform=Android
-UpdateIfNeeded=false`. Allow at least 40 GB free on `X:` and `I:` for a full build.

## 3. Packaging scripts (project root)

The scripts build, cook, stage, pak and archive. Only the Linux server script also deploys (user rule, 2026-12-27): after a successful build it replaces the live deployment without prompting. Nothing is ever installed or uninstalled automatically.

| Script | Target | Output | Notes |
|---|---|---|---|
| `WindowsCookInConsole.bat` | `ZeroPayVR`, Win64, Development | `I:\GameDev\Builds\Win64_Dev_UE59` | Close Unreal Editor first. |
| `LinuxServerCookInConsole.bat` | `ZeroPayVRServer`, Linux, Development | `I:\GameDev\Builds\LinuxServer_Dev_UE59` (staging), then the live deployment | After a successful build (UAT exit 0) runs `DeployLinuxServer.sh` automatically; a failed build leaves the live deployment unchanged. Stop the Ubuntu server before building and restart it afterwards. |
| `DeployLinuxServer.sh` (Git Bash) | – | `I:\GameDev\ZP_Bin_LinuxServer\LinuxServer` (= `/media/sf_LinuxServer`) | Runs on Windows (Git Bash), not on the VM. Called by `LinuxServerCookInConsole.bat`; can also be run by hand. No prompt; backs up the deployment; keeps `ServerSample.json` (both copies), `ZeroPayVR/Saved/Config` and downloaded mods (`ZeroPayVR/Saved/Mods`). Use `--drop-mods` after an engine upgrade or mod-format change. |
| `Quest3CookInConsole.bat` | `ZeroPayVR`, Android ARM64, ASTC, Development | `I:\GameDev\Builds\Android_ASTC_Dev_UE59\ZeroPayVR-arm64.apk` | Includes the mandatory Quest game-instance cook root (below). |

The exact validated commands (all with `-ScriptsForProject=<uproject> -project=<uproject>`):

```
Win64 : BuildCookRun -target=ZeroPayVR -platform=Win64 -clientconfig=Development
        -build -cook -stage -package -pak -compressed -prereqs -CrashReporter
        -archive -archivedirectory=I:\GameDev\Builds\Win64_Dev_UE59 -unattended -utf8output -nop4
Linux : BuildCookRun -target=ZeroPayVRServer -server -noclient -serverplatform=Linux -serverconfig=Development
        -nocompileeditor -build -cook -stage -package -pak -compressed -prereqs -CrashReporter
        -archive -archivedirectory=I:\GameDev\Builds\LinuxServer_Dev_UE59 -unattended -utf8output -nop4
Quest : BuildCookRun -target=ZeroPayVR -platform=Android -cookflavor=ASTC -clientconfig=Development
        -nocompileeditor -build -cook -stage -package -pak -compressed -prereqs -CrashReporter
        -AdditionalCookerOptions=-PACKAGE=/ZeroPayMod/Oculus/GameInstanceSupport/BP_ZP_GameInstance_OVR_r1
        -archive -archivedirectory=I:\GameDev\Builds\Android_ASTC_Dev_UE59 -unattended -utf8output -nop4
```

Typical durations: first Android run 43 min (26 min compile); first Linux run similar; reruns with an up-to-date
build and a warm DDC take 2–5 min. UE 5.9 without ZenStore always performs a FULL cook (deletes and recooks the
platform's cooked output).

### 3.1 Quest-specific rules

* **The `-PACKAGE=…BP_ZP_GameInstance_OVR_r1` cook root is mandatory.** `BP_ZP_GameInstance_r1` loads it by soft
  class path, so the cooker never discovers it, and without it Meta → EOS login breaks silently (the cook still
  reports 0 errors). Config-based alternatives do not work in UE 5.9: `Config/Android/DefaultGame.ini` is not a
  config layer and uses a non-existent key, and a platform-layer `DirectoriesToAlwaysCook` is ignored because the
  cooker reads the host's packaging settings. Never add this asset to Windows or Linux builds.
* **Install manually as an update:** `adb install -r "I:\GameDev\Builds\Android_ASTC_Dev_UE59\ZeroPayVR-arm64.apk"`.
  **Never run the UAT-generated `Install_ZeroPayVR-arm64.bat`/`Uninstall_…bat`**: they uninstall the app and delete
  `/sdcard/UnrealGame/ZeroPayVR` (saves, settings, downloaded mods).
* Identity and signing come from `Config/DefaultEngine.ini` and are unchanged: `com.GingerNinja.ZeroPayVR`,
  versionCode 7 (`StoreVersion`), supported devices `quest2|questpro|quest3|quest3s`, ARM64 only,
  `bPackageDataInsideApk=True` (no separate OBB). Development builds are signed with the Android debug certificate,
  the same as the UE 5.5 Quest builds, so they update in place.
* UE 5.9 raises `minSdkVersion` from 25 to 32 automatically (NDK API level). `targetSdkVersion` stays 32.
* **Quest 3 standalone runs at 1x MSAA (2026-12-21).** `Config/DefaultDeviceProfiles.ini` adds `r.MSAACount=1` to the
  engine's `Meta_Quest_3` device profile as the workaround for the unresolved Quest GPU hang
  (`UE5.9_Migration_TechnicalDebt.md`, "Quest 3 GPU hang"). The file must be in the Android pak
  (`ZeroPayVR/Config/DefaultDeviceProfiles.ini`); check it when verifying a Quest package, and check the device log for
  `Selected Device Profile: [Meta_Quest_3]` and `r.MSAACount = "1"`. Never ship a Quest package with
  `debug.ue.commandline`, `UECommandLine.txt` or `[ConsoleVariables]` overriding it. Other Quest models and
  Windows/PCVR keep `r.MSAACount=4` from `DefaultEngine.ini`.

### 3.2 What every base-game and server package must preserve

* Pak-only format (`-pak -compressed`), never loose files.
* `DirectoriesToNeverCook`: `/Game/NEW`, `/Game/ZeroPayMods`, `/Game/CodZombies` (all descendants). `/ZeroPayMod` and
  `/ZeroPayModCore` (plugin mounts) cook normally. UGC cooks that the user explicitly requests are exempt.
* `Config/DefaultPakFileRules.ini` excludes the editor-only ToolsetRegistry manifest seed; no AI/MCP plugin is
  enabled for packaged targets.
* `CookContentMissingSeverity=Error`. Never use `-skipcook` or lower severity to get past a cook error.
* UGC mod cooks (ZeroPay mod pipeline) remove the `/Game/ZeroPayMods` never-cook entry for their own cook process
  only (`-ini:...:-DirectoriesToNeverCook=...`, 2026-12-17) and refuse to build an empty mod pak; base-game and server
  cooks are unaffected. See `UE5.9_Migration_ProjectRules.md` §4.
* Cook metadata for the UGC pipeline: `Saved/Cooked/<Platform>/ZeroPayVR/Metadata/` (`DevelopmentAssetRegistry.bin`
  etc.) is regenerated by each cook. Copies from the validated builds are in
  `Saved/PackagingDiagnostics_*/CookMetadata/` (without `Crypto.json`, which must never be shared).
* UGC pak/zip/upload safety (2026-12-18, after the UGC5199871 server crash: UE 5.9 UnrealPak refuses to overwrite an
  existing pak, the pipeline ran it through `cmd /k` and so zipped and uploaded the old UE 5.5 paks). Deliberately
  minimal; otherwise Cook & Pack behaves as in UE 5.5 (same cook command, pak list, filters and AssetRegistry handling).
  Code: `Plugins/ZeroPayEditorButtonsPlugin/.../ZeroPayModPackaging.{h,cpp}`, gates in `ZeroPay_ModEngine_Download.cpp`
  (zip) and `ZeroPay_ModUploadFunctionLib.cpp` (upload), editor builds only.
  * UnrealPak runs directly (no `cmd.exe`, output pipe only), output in the Output Log as `LogZeroPayModPackaging`, real
    exit code, into `Saved/Workshop/<Platform>/Staging_<guid>/`. The new pak replaces `<Platform>.pak` only if UnrealPak
    returned 0 and the pak is non-empty, mounts at `../../../ZeroPayMods/UGC<ID>/` and contains
    `ZeroPayDefinition.uasset` (plus the existing guard that the pak list holds mod files).
  * Cook & Pack start resets `Saved/Workshop/ZeroPayModPackagingState.json` and deletes the `<Platform>.zip` files of all
    platforms. The state becomes `Ready` only when every requested platform succeeded. Zip requires `Ready`, the platform
    to be requested and the pak to be written by that operation; upload additionally requires the zip to be written by it
    and mod ID = UGC ID.
  * Optional diagnostic: `ZeroPay.UGC.VerifyPak 1` (editor console) also runs `UnrealPak <pak> -Verify` (full hash check).
  * A first, more extensive version (pak list parser, per-package header and index validation) crashed the editor
    (endless loop in its pak list parser: `FString::Find` clamps the start position to the last character, so the closing
    quote was found again forever) and was removed the same day.

### 3.3 Verifying a package (do this every time)

List the pak with `X:\UE5.9\Engine\Binaries\Win64\UnrealPak.exe <pak> -List -cryptokeys=<Saved/Cooked/.../Metadata/Crypto.json>`
and check: 0 entries under `Content/NEW/`, `Content/ZeroPayMods/`, `Content/CodZombies/`, 0 `ToolsetRegistry`
entries; the four maps are present; on Quest, `ZeroPayMod/Content/Oculus/GameInstanceSupport/BP_ZP_GameInstance_OVR_r1`
is present. Logs and listings from the validated builds are in `Saved/PackagingDiagnostics_*`.

### Credential preflight (2026-12-16)

All three scripts first run `Tools/Credentials/Check-ZeroPayCredentials.ps1 -Target <Windows|Quest|LinuxServer>` and
stop before UAT if a git-ignored credential file is missing or incomplete, the trusted-server artifact is in the
client-staged file, or a secret is tracked. Credentials live in `Config/GeneratedEngine.ini` (all packages),
`Config/DedicatedServerEngine.ini` (Linux server package only) and `Config/UserEngine.ini` (never packaged). After each
package also verify, by fingerprint only, that no client pak contains `DedicatedServerEngine.ini` or the server secret.
Details: `Docs/Credentials.md`.

## 4. Engine-adjacent customisations that must survive upgrades

* **VRExpansionPlugin** – ZeroPay `VRSliderComponent` progress events (`// ZeroPay`); see ProjectRules §2.
* **MetaXRPlatform telemetry workaround** – `OVRPlatformEngineTelemetry.cpp` is patched, gated by
  `PLATFORM_WINDOWS && ZEROPAY_DISABLE_OVR_UNIFIED_TELEMETRY`, to stop a fatal crash in Meta's unified telemetry on
  Windows. Android is unaffected. The plugin is not in git; the patch and both file versions are in
  `I:\GameDev\Backups\ZeroPayVR_MetaXRPlatform_TelemetryWorkaround_2026-12-15\`. See ThirdParty doc.
* **MetaXRPlatform: no Meta Platform subsystem on Windows** (`ZEROPAY_DISABLE_OVR_SUBSYSTEM_ON_WINDOWS`), restored
  from UE 5.5 on 2026-12-16; Quest only uses Meta Platform. Not in git: backup and patch in the ThirdParty doc.
* **EIK crash guards** (voice channel callbacks, `GetUserUniqueID`, `FindSessionByID`), restored from UE 5.5.
* All engine and plugin customisations: `UnrealEngine_Customisations.md`.
* **EOS SDK binaries** (EIK) – not in git; restore from backup (ThirdParty doc).
* VR movement stays on the existing VRE character movement; replication stays non-Iris. Rendering: mobile forward,
  Vulkan, multiview, ASTC on Quest; MSAA ×4 everywhere except Quest 3 standalone (×1, device profile workaround,
  §3.1); no Substrate, Nanite, Lumen or VSM.

## 5. Known limitations

* **UGC content cooked with UE 5.5 does not load in UE 5.9 builds.** Every mod (`/Game/ZeroPayMods/UGC*`) must be
  recooked with UE 5.9 for each platform through the ZeroPay mod pipeline before it is redistributed on mod.io.
  The previous server's UE 5.5 mods are kept only in the deployment backup.
* mod.io game 10012 must stay accepted/visible; while it is Hidden, anonymous downloads return 404.
* `libEOSSDK.so` (EIK's EOS SDK) has 4 KB ELF alignment: fine on Quest, would matter only on Google Play 16 KB-page
  devices.
* Open gameplay, performance and networking issues are listed in `UE5.9_Migration_TechnicalDebt.md`
  ("Deferred issues" and the EIK sections).

## 6. Package history

| Date | Packages | Notes |
|---|---|---|
| 2026-12-15/16 | First validated set, preserved as `I:\GameDev\Builds\*_validated_2026-12-16` | Runtime-tested on all platforms. **The Windows package (built 2026-12-15 14:50) predates the mod.io diagnostic logging** (`[ZeroPay mod.io] … failed`, added 16:22); the Linux server and Quest packages contain it. |
| 2026-12-16 (evening) | `Win64_Dev_UE59`, `LinuxServer_Dev_UE59`, `Android_ASTC_Dev_UE59` | Rebuilt after restoring the UE 5.5 plugin customisations (`UnrealEngine_Customisations.md` P1–P4). UAT exit 0 and 0 cook errors on all three; pak content lists identical to the validated set; all three contain the mod.io diagnostics. **Runtime regression testing passed (reported by the user, 2026-12-16): Windows, Quest 3, Linux dedicated server connectivity and voice.** These are the current reference packages. Diagnostics: `Saved/PackagingDiagnostics_PluginRestore_2026-12-16/`. |
| 2026-12-17 | `Win64_Dev_UE59`, `LinuxServer_Dev_UE59`, `Android_ASTC_Dev_UE59` | Rotated credentials + dedicated-server voice tokens (`Credentials.md` §2a). Previous set preserved as `*_pluginRestore_2026-12-16`. UAT exit 0, 0 cook errors on all three (warnings 70/64/64). Pak lists identical to the previous set except the new `Config/GeneratedEngine.ini` (all) and `Config/DedicatedServerEngine.ini` (Linux only). Fingerprint verification: Windows/Quest hold only `ClientArtifact` + mod.io key, no server secret, no VoiceArtifact; Linux holds `ServerArtifact` (private development build, never distribute); no old credential value, signing password, keystore, JWT/Bearer token in any package; Quest: AFS USB-only (`bAllowNetworkConnection=false` in the manifest), debug-signed (same certificate as before), OVR game instance present; the AFS token is embedded in the development APK's dex by design. Linux server deployed 2026-12-17 11:08 with `DeployLinuxServer.sh` (mods, `ServerSample.json` ×2 and `Saved/Config` kept); backup `I:\GameDev\Backups\ZP_Bin_LinuxServer_2026-12-17_110809` (private: contains server credentials). **Runtime testing passed 2026-12-17** (user + log review): Windows ↔ Quest voice through the Linux server with server-issued tokens, positional audio, Quest standby reconnection; respawn and map travel not exercised (`UE5.9_Migration_TechnicalDebt.md`, voice section). Diagnostics: `Saved/PackagingDiagnostics_CredRotation_2026-12-17/`. |
| 2026-12-17 (evening) | `Win64_Dev_UE59`, `LinuxServer_Dev_UE59`, `Android_ASTC_Dev_UE59` | **Current packages, pending manual runtime testing.** Engine patch E59-1 (inline shader map identity, `UnrealEngine_Customisations.md` §2a) in every binary; Quest colour-fade Blueprint correction (`BP_ZP_PlayerController_r1`, `BP_ZP_VRCharacter_r1`) cooked into all three (full cook); Development Editor rebuilt with the UGC mod-cook correction. UAT exit 0, 0 cook errors (warnings 71/65/65). Pak lists identical to the previous set except the removed empty `Engine/Config/DefaultEngine.ini` (engine quarantine). 0 excluded-content, ShaderArchive and ToolsetRegistry/MCP entries; credentials verified by fingerprint (Windows/Quest client only, Linux `ServerArtifact` private); Quest: OVR game instance present, `com.GingerNinja.ZeroPayVR` v7, same debug certificate, AFS USB-only. Previous set moved to `*_E59-1_preQuestFix_2026-12-17`. Nothing deployed or installed. Details: `UnrealEngine_Customisations.md` §2b; diagnostics: `Saved/PackagingDiagnostics_QuestFadeFix_2026-12-17/`. |
| 2026-12-18 | `Android_ASTC_Dev_UE59` only (previous Quest package kept as `Android_ASTC_Dev_UE59_preE59-2_2026-12-17`) | **Engine shader patch E59-2** (Quest lightmap flicker, `UnrealEngine_Customisations.md` §2a) on top of E59-1. Full cook, 0 errors / 65 warnings, UAT exit 0, 740 shaders recompiled (DDC kept); pak list identical to the previous Quest package (16,567 entries), exclusions and OVR game instance verified, client config identical. **Quest runtime validation passed (user, 2026-12-18):** lightmap flicker gone with `UseCachedCommands=1`; no measurable CPU/GPU cost against the 2026-12-17 cached-command baseline (render thread +0.06 ms, RHI −0.01 ms, GPU −0.36 ms; details in `UnrealEngine_Customisations.md` §2a, E59-2). The Windows and Linux server packages from 2026-12-17 (evening) do not contain E59-2 yet (not rebuilt). |
| 2026-12-21 | none built by this change (source and config only) | **Quest GPU hang investigation closed.** Engine: E59-3 diagnostic journal removed, E59-5 cancelled, E59-1/E59-2/E59-4 active. Project: new `Config/DefaultDeviceProfiles.ini` (Quest 3 standalone `r.MSAACount=1`). **Rebuild required:** Development Editor (its RHI/VulkanRHI modules of 2026-12-20 still contain the journal) and the Quest package (the installed APK of 2026-12-21 10:16 contains the journal and has no device profile override, so it still hangs on travel at 4x). The Windows and Linux server packages of 2026-12-17 never contained E59-3 and are not affected by the device profile; rebuild them only when convenient (they would pick up E59-4, which has no effect outside mobile Vulkan). No recook of UE 5.9 UGC is needed. Final Quest verification (TDM, DebugMod, Der Riese, GunRange at the packaged default) is pending. |
| 2026-12-21 (16:56) | `Android_ASTC_Dev_UE59` (APK SHA-256 `9c0f888f…0e7be8`, build-id `1026d3c3…`); Development Editor rebuilt | **Current Quest package.** E59-1, E59-2, E59-4; no E59-3 (no journal text in `libUnreal.so` or its symbols). Pak: 16,569 entries, the only change is the added `ZeroPayVR/Config/DefaultDeviceProfiles.ini`; 0 entries from `/Game/NEW`, `/Game/ZeroPayMods`, `/Game/CodZombies`; OVR game instance present; symbols `Binaries/Android/ZeroPayVR-arm64.so` match. Installed with `adb install -r`. **Runtime (user + logs): `Meta_Quest_3` selected, `r.MSAACount` 1 from the device profile, original fully populated TDM played without a GPU hang.** DebugMod, Der Riese and GunRange are pending regression tests (`UE5.9_Migration_TechnicalDebt.md`, "Quest 3 GPU hang"). Windows and Linux server packages are still those of 2026-12-17. |

Build note: UBT's adaptive unity build compiles locally modified files on their own. Clang (Linux, Android) then
reported `-Wunreachable-code-break` errors in `EIK_BlueprintFunctions.cpp` (`GetLoginStatus`) that the unity build had
hidden. The three unreachable `break;` statements after `return` were removed (no behaviour change).
