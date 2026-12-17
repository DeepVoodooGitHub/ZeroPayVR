@echo off
rem ============================================================================================================
rem  ZeroPayVR - native Quest (Android ARM64, ASTC) Development package, UE 5.9.
rem  Reference: first validated UE 5.9 Quest build, 2026-12-16 (Docs/UE5.9_Migration_Packaging.md).
rem
rem  * Builds, cooks, stages, paks and archives ONLY. It never installs, uninstalls or deletes anything on a device.
rem  * The -PACKAGE= cook root below is MANDATORY: BP_ZP_GameInstance_r1 loads BP_ZP_GameInstance_OVR_r1 (Meta user
rem    ID / nonce -> EOS login) by soft class path at runtime, so the cooker cannot discover it. Without it the APK is
rem    silently missing the Quest game instance. It is Android-only: never add it to Windows or Linux server builds.
rem  * Package name, versionCode, supported devices and SDK levels come from Config/DefaultEngine.ini
rem    ([/Script/AndroidRuntimeSettings.AndroidRuntimeSettings]); this script does not override any of them.
rem    Development builds are signed with the Android debug key. Release signing settings live only in the git-ignored
rem    Config/UserEngine.ini, with the keystore outside the repository (Docs/Credentials.md).
rem  * Never-cook exclusions (/Game/NEW, /Game/ZeroPayMods, /Game/CodZombies) and pak rules come from config.
rem
rem  Install on a headset MANUALLY, as an in-place update that keeps app data and downloaded mods:
rem      adb install -r "I:\GameDev\Builds\Android_ASTC_Dev_UE59\ZeroPayVR-arm64.apk"
rem  Do NOT use the generated Install_ZeroPayVR-arm64.bat: it uninstalls the app and deletes /sdcard/UnrealGame/ZeroPayVR.
rem ============================================================================================================
setlocal
set UE_ROOT=X:\UE5.9
set PROJECT=I:\GameDev\ZeroPayVR\ZeroPayVR.uproject
set ARCHIVE=I:\GameDev\Builds\Android_ASTC_Dev_UE59

rem Credential preflight: checks the git-ignored local credential files (Docs/Credentials.md) and that no secret is
rem tracked. It prints names only, never values. Credentials are never passed on the command line.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Tools\Credentials\Check-ZeroPayCredentials.ps1" -Target Quest
if errorlevel 1 (
    echo.
    echo Credential preflight FAILED - nothing was built. Needs Config\GeneratedEngine.ini; release signing needs Config\UserEngine.ini.
    pause
    exit /b 1
)

if exist "%ARCHIVE%\ZeroPayVR-arm64.apk" (
    echo Previous package found in %ARCHIVE% - it will be overwritten. Move it aside first if you want to keep it.
    pause
)

call "%UE_ROOT%\Engine\Build\BatchFiles\RunUAT.bat" -ScriptsForProject="%PROJECT%" BuildCookRun -project="%PROJECT%" ^
 -target=ZeroPayVR -platform=Android -cookflavor=ASTC -clientconfig=Development ^
 -nocompileeditor -build -cook -stage -package -pak -compressed -prereqs -CrashReporter ^
 -AdditionalCookerOptions=-PACKAGE=/ZeroPayMod/Oculus/GameInstanceSupport/BP_ZP_GameInstance_OVR_r1 ^
 -archive -archivedirectory="%ARCHIVE%" -unattended -utf8output -nop4
set UAT_EXIT=%ERRORLEVEL%

echo.
echo UAT exit code: %UAT_EXIT%  (0 = success)
echo Verify before installing: the pak must contain ZeroPayMod/Content/Oculus/GameInstanceSupport/BP_ZP_GameInstance_OVR_r1.
pause
exit /b %UAT_EXIT%
