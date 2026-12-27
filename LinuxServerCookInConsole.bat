@echo off
rem ============================================================================================================
rem  ZeroPayVR - Linux x86-64 dedicated server (ZeroPayVRServer) Development package, UE 5.9.
rem  Reference: first validated UE 5.9 Linux server build, 2026-12-16 (Docs/UE5.9_Migration_Packaging.md).
rem
rem  * Builds, cooks, stages, paks and archives into the staging folder I:\GameDev\Builds\LinuxServer_Dev_UE59, then,
rem    ONLY if the build succeeded, deploys it without prompting to the live folder
rem    I:\GameDev\ZP_Bin_LinuxServer\LinuxServer (the Ubuntu VM share /media/sf_LinuxServer) with DeployLinuxServer.sh
rem    (Git Bash, on this Windows machine). The deploy backs up the current deployment and keeps ServerSample.json,
rem    Saved/Config and the downloaded mods. Stop the Ubuntu server before building; restart it afterwards.
rem  * Requires the Linux cross-compile toolchain v26_clang-20.1.8-rockylinux8 (LINUX_MULTIARCH_ROOT).
rem  * Never-cook exclusions (/Game/NEW, /Game/ZeroPayMods, /Game/CodZombies) and pak rules come from config.
rem  * If clang crashes with "frontend command failed due to signal" (seen once, non-deterministic), rerun the script.
rem ============================================================================================================
setlocal
set UE_ROOT=X:\UE5.9
set PROJECT=I:\GameDev\ZeroPayVR\ZeroPayVR.uproject
set ARCHIVE=I:\GameDev\Builds\LinuxServer_Dev_UE59

rem Credential preflight: checks the git-ignored local credential files (Docs/Credentials.md) and that no secret is
rem tracked. It prints names only, never values. Credentials are never passed on the command line.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Tools\Credentials\Check-ZeroPayCredentials.ps1" -Target LinuxServer
if errorlevel 1 (
    echo.
    echo Credential preflight FAILED - nothing was built. Needs Config\GeneratedEngine.ini and Config\DedicatedServerEngine.ini - trusted-server credentials.
    pause
    exit /b 1
)

if exist "%ARCHIVE%\ZeroPayVR" echo Previous staging package in %ARCHIVE% will be overwritten.

call "%UE_ROOT%\Engine\Build\BatchFiles\RunUAT.bat" -ScriptsForProject="%PROJECT%" BuildCookRun -project="%PROJECT%" ^
 -target=ZeroPayVRServer -server -noclient -serverplatform=Linux -serverconfig=Development ^
 -nocompileeditor -build -cook -stage -package -pak -compressed -prereqs -CrashReporter ^
 -archive -archivedirectory="%ARCHIVE%" -unattended -utf8output -nop4
set UAT_EXIT=%ERRORLEVEL%

echo.
echo UAT exit code: %UAT_EXIT%  (0 = success)
if not "%UAT_EXIT%"=="0" (
    echo Build FAILED - the live deployment was NOT changed.
    pause
    exit /b %UAT_EXIT%
)

rem Successful build: replace the live deployment (no prompt).
set GIT_BASH=C:\Program Files\Git\bin\bash.exe
if not exist "%GIT_BASH%" (
    echo Git Bash not found at %GIT_BASH% - the build is staged in %ARCHIVE% but was NOT deployed.
    pause
    exit /b 1
)
"%GIT_BASH%" "%~dp0DeployLinuxServer.sh"
set DEPLOY_EXIT=%ERRORLEVEL%
echo.
if "%DEPLOY_EXIT%"=="0" (
    echo Deployed to I:\GameDev\ZP_Bin_LinuxServer\LinuxServer. On Ubuntu: cd /media/sf_LinuxServer ^&^& ./ZeroPayVRServer.sh -log
) else (
    echo DEPLOY FAILED (exit code %DEPLOY_EXIT%^) - check the messages above. The build is staged in %ARCHIVE%.
)
pause
exit /b %DEPLOY_EXIT%
