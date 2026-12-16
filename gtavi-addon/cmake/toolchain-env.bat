@echo off
rem ---------------------------------------------------------------------------
rem Toolchain environment for the GTA VI restoration addon.
rem
rem Two paths:
rem   1. A standard MSVC environment (a Developer Command Prompt, or CI after
rem      ilammy/msvc-dev-cmd): cl.exe is on PATH. CMake, Ninja and the Windows
rem      SDK tools are resolved individually from PATH (or from CMAKE_EXE,
rem      NINJA_EXE, AR_EXE, RC_EXE, MT_EXE when pre-set), and a missing tool is
rem      named instead of silently falling back to this PC's paths.
rem   2. This PC's fallback, used only when cl.exe is NOT on PATH: MSVC
rem      (F:\VS C++) is pointed at a minimal extracted Windows SDK
rem      (E:\xcl-toolchain\sdk\c) that a previous session set up for Rust builds.
rem
rem Usage:  call cmake\toolchain-env.bat
rem ---------------------------------------------------------------------------
setlocal

where cl.exe >nul 2>nul
if errorlevel 1 goto local_env

rem ---- standard MSVC environment -------------------------------------------
if not defined INCLUDE (
    echo [toolchain] cl.exe is on PATH but INCLUDE is not set; use a Developer Command Prompt or ilammy/msvc-dev-cmd & exit /b 1
)
if not defined LIB (
    echo [toolchain] cl.exe is on PATH but LIB is not set; use a Developer Command Prompt or ilammy/msvc-dev-cmd & exit /b 1
)

if not defined CMAKE_EXE for /f "delims=" %%A in ('where cmake.exe 2^>nul') do if not defined CMAKE_EXE set "CMAKE_EXE=%%A"
if not defined CMAKE_EXE (
    echo [toolchain] standard MSVC environment found but cmake.exe is not on PATH; set CMAKE_EXE & exit /b 1
)
if not defined NINJA_EXE for /f "delims=" %%A in ('where ninja.exe 2^>nul') do if not defined NINJA_EXE set "NINJA_EXE=%%A"
if not defined NINJA_EXE (
    echo [toolchain] standard MSVC environment found but ninja.exe is not on PATH; set NINJA_EXE & exit /b 1
)

if not defined AR_EXE for /f "delims=" %%A in ('where lib.exe 2^>nul') do if not defined AR_EXE set "AR_EXE=%%A"
if not defined AR_EXE if defined VCToolsInstallDir if exist "%VCToolsInstallDir%bin\Hostx64\x64\lib.exe" set "AR_EXE=%VCToolsInstallDir%bin\Hostx64\x64\lib.exe"
if not defined AR_EXE (
    echo [toolchain] standard MSVC environment found but lib.exe is missing; set AR_EXE & exit /b 1
)

if not defined RC_EXE for /f "delims=" %%A in ('where rc.exe 2^>nul') do if not defined RC_EXE set "RC_EXE=%%A"
if not defined RC_EXE if defined WindowsSdkDir if defined WindowsSDKVersion if exist "%WindowsSdkDir%bin\%WindowsSDKVersion%x64\rc.exe" set "RC_EXE=%WindowsSdkDir%bin\%WindowsSDKVersion%x64\rc.exe"
if not defined RC_EXE if defined WindowsSdkBinPath if exist "%WindowsSdkBinPath%x64\rc.exe" set "RC_EXE=%WindowsSdkBinPath%x64\rc.exe"
if not defined RC_EXE (
    echo [toolchain] standard MSVC environment found but rc.exe is missing; set RC_EXE & exit /b 1
)

if not defined MT_EXE for /f "delims=" %%A in ('where mt.exe 2^>nul') do if not defined MT_EXE set "MT_EXE=%%A"
if not defined MT_EXE if defined WindowsSdkDir if defined WindowsSDKVersion if exist "%WindowsSdkDir%bin\%WindowsSDKVersion%x64\mt.exe" set "MT_EXE=%WindowsSdkDir%bin\%WindowsSDKVersion%x64\mt.exe"
if not defined MT_EXE if defined WindowsSdkBinPath if exist "%WindowsSdkBinPath%x64\mt.exe" set "MT_EXE=%WindowsSdkBinPath%x64\mt.exe"
if not defined MT_EXE (
    echo [toolchain] standard MSVC environment found but mt.exe is missing; set MT_EXE & exit /b 1
)

if not exist "%AR_EXE%" (
    echo [toolchain] AR_EXE not found: "%AR_EXE%" & exit /b 1
)
if not exist "%RC_EXE%" (
    echo [toolchain] RC_EXE not found: "%RC_EXE%" & exit /b 1
)
if not exist "%MT_EXE%" (
    echo [toolchain] MT_EXE not found: "%MT_EXE%" & exit /b 1
)
goto export

rem ---- local fallback -------------------------------------------------------
:local_env
set "MSVC_ROOT=F:\VS C++\VC\Tools\MSVC\14.51.36231"
set "SDK_ROOT=E:\xcl-toolchain\sdk\c"
set "SDK_VER=10.0.28000.0"

if not exist "%MSVC_ROOT%\bin\Hostx64\x64\cl.exe" (
    echo [toolchain] no standard MSVC environment and cl.exe not found at "%MSVC_ROOT%\bin\Hostx64\x64" & exit /b 1
)
if not exist "%SDK_ROOT%\Include\%SDK_VER%\ucrt\stddef.h" (
    echo [toolchain] minimal Windows SDK not found at "%SDK_ROOT%" & exit /b 1
)

set "INCLUDE=%MSVC_ROOT%\include;%SDK_ROOT%\Include\%SDK_VER%\ucrt;%SDK_ROOT%\Include\%SDK_VER%\um;%SDK_ROOT%\Include\%SDK_VER%\shared"
set "LIB=%MSVC_ROOT%\lib\x64;%SDK_ROOT%\um\x64;%SDK_ROOT%\ucrt\x64"
set "PATH=%MSVC_ROOT%\bin\Hostx64\x64;%SDK_ROOT%\bin\%SDK_VER%\x64;%PATH%"

REM CMake's MSVC link wrapper runs the resource compiler and the manifest tool.
REM They live in the minimal SDK's bin folder, which is NOT a normal Windows SDK
REM layout, so CMake cannot find them by itself: pass them explicitly.
set "RC_EXE=%SDK_ROOT%\bin\%SDK_VER%\x64\rc.exe"
set "MT_EXE=%SDK_ROOT%\bin\%SDK_VER%\x64\mt.exe"
if not exist "%RC_EXE%" (echo [toolchain] rc.exe not found at "%RC_EXE%" & exit /b 1)
if not exist "%MT_EXE%" (echo [toolchain] mt.exe not found at "%MT_EXE%" & exit /b 1)

REM CMAKE_AR must be the library archiver, not the bare word "lib": CMake reads
REM a relative value as a path and looks for it inside the build folder.
set "AR_EXE=%MSVC_ROOT%\bin\Hostx64\x64\lib.exe"
if not exist "%AR_EXE%" (echo [toolchain] lib.exe not found at "%AR_EXE%" & exit /b 1)

set "CMAKE_EXE=C:\Program Files\Microsoft Visual Studio\18\Insiders\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
set "NINJA_EXE=C:\Program Files\Microsoft Visual Studio\18\Insiders\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"

if not exist "%CMAKE_EXE%" (
    echo [toolchain] cmake.exe not found at "%CMAKE_EXE%" & exit /b 1
)
if not exist "%NINJA_EXE%" (
    echo [toolchain] ninja.exe not found at "%NINJA_EXE%" & exit /b 1
)
goto export

:export
REM CMake writes these paths into its generated files unescaped, so a backslash
REM before 'x' ("\xcl-toolchain") is read as an escape and fails to parse.
REM Hand CMake forward slashes; keep the native form for cmd.
set "RC_EXE_FWD=%RC_EXE:\=/%"
set "MT_EXE_FWD=%MT_EXE:\=/%"
set "AR_EXE_FWD=%AR_EXE:\=/%"

rem endlocal would drop the environment, so hand it back to the caller.
endlocal & (
    set "INCLUDE=%INCLUDE%"
    set "LIB=%LIB%"
    set "PATH=%PATH%"
    set "CMAKE_EXE=%CMAKE_EXE%"
    set "NINJA_EXE=%NINJA_EXE%"
    set "RC_EXE=%RC_EXE%"
    set "MT_EXE=%MT_EXE%"
    set "RC_EXE_FWD=%RC_EXE_FWD%"
    set "MT_EXE_FWD=%MT_EXE_FWD%"
    set "AR_EXE=%AR_EXE%"
    set "AR_EXE_FWD=%AR_EXE_FWD%"
)
exit /b 0
