@echo off
rem ============================================================================================================
rem  ZeroPayVR - Windows (Win64) Development game package (desktop + PCVR), UE 5.9.
rem  Reference: validated UE 5.9 Windows build, 2026-12-15 (Docs/UE5.9_Migration_Packaging.md).
rem
rem  * Builds, cooks, stages, paks and archives only. Close Unreal Editor first.
rem  * Never-cook exclusions (/Game/NEW, /Game/ZeroPayMods, /Game/CodZombies) and pak rules come from config.
rem  * Never use -skipcook to get past a cook error: fix the dependency (CookContentMissingSeverity=Error is intended).
rem ============================================================================================================
setlocal
set UE_ROOT=X:\UE5.9
set PROJECT=I:\GameDev\ZeroPayVR\ZeroPayVR.uproject
set ARCHIVE=I:\GameDev\Builds\Win64_Dev_UE59

rem Credential preflight: checks the git-ignored local credential files (Docs/Credentials.md) and that no secret is
rem tracked. It prints names only, never values. Credentials are never passed on the command line.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Tools\Credentials\Check-ZeroPayCredentials.ps1" -Target Windows
if errorlevel 1 (
    echo.
    echo Credential preflight FAILED - nothing was built. Needs Config\GeneratedEngine.ini - player-client credentials.
    pause
    exit /b 1
)

if exist "%ARCHIVE%\ZeroPayVR.exe" (
    echo Previous package found in %ARCHIVE% - it will be overwritten. Move it aside first if you want to keep it.
    pause
)

call "%UE_ROOT%\Engine\Build\BatchFiles\RunUAT.bat" -ScriptsForProject="%PROJECT%" BuildCookRun -project="%PROJECT%" ^
 -target=ZeroPayVR -platform=Win64 -clientconfig=Development ^
 -build -cook -stage -package -pak -compressed -prereqs -CrashReporter ^
 -archive -archivedirectory="%ARCHIVE%" -unattended -utf8output -nop4
set UAT_EXIT=%ERRORLEVEL%

echo.
echo UAT exit code: %UAT_EXIT%  (0 = success)
pause
exit /b %UAT_EXIT%
