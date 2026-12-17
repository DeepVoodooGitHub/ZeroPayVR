@echo off
rem ============================================================================================================
rem  ZeroPayVR - Linux x86-64 dedicated server (ZeroPayVRServer) Development package, UE 5.9.
rem  Reference: first validated UE 5.9 Linux server build, 2026-12-16 (Docs/UE5.9_Migration_Packaging.md).
rem
rem  * Builds, cooks, stages, paks and archives into a STAGING folder only. It never touches the live deployment
rem    I:\GameDev\ZP_Bin_LinuxServer\LinuxServer (the Ubuntu VM share /media/sf_LinuxServer).
rem  * Deploy afterwards, manually and with the server stopped, with DeployLinuxServer.sh (Git Bash). It backs up the
rem    current deployment and keeps ServerSample.json and Saved/Config.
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

if exist "%ARCHIVE%\ZeroPayVR" (
    echo Previous staging package found in %ARCHIVE% - it will be overwritten. Move it aside first if you want to keep it.
    pause
)

call "%UE_ROOT%\Engine\Build\BatchFiles\RunUAT.bat" -ScriptsForProject="%PROJECT%" BuildCookRun -project="%PROJECT%" ^
 -target=ZeroPayVRServer -server -noclient -serverplatform=Linux -serverconfig=Development ^
 -nocompileeditor -build -cook -stage -package -pak -compressed -prereqs -CrashReporter ^
 -archive -archivedirectory="%ARCHIVE%" -unattended -utf8output -nop4
set UAT_EXIT=%ERRORLEVEL%

echo.
echo UAT exit code: %UAT_EXIT%  (0 = success)
echo Staged package: %ARCHIVE%  - deploy manually with DeployLinuxServer.sh once the Ubuntu server is stopped.
pause
exit /b %UAT_EXIT%
