@echo off
rem ---------------------------------------------------------------------------
rem Toolchain environment for the GTA VI restoration addon.
rem
rem Why this file exists: this PC has MSVC (F:\VS C++) but NO Windows SDK is
rem installed, so a plain "x64 Native Tools" prompt cannot compile anything that
rem includes stddef.h / windows.h. E:\xcl-toolchain\sdk\c holds a minimal
rem extracted Windows SDK that a previous session set up for Rust builds.
rem We point INCLUDE/LIB/PATH at those three pieces directly.
rem
rem Usage:  call cmake\toolchain-env.bat
rem ---------------------------------------------------------------------------
setlocal

set "MSVC_ROOT=F:\VS C++\VC\Tools\MSVC\14.51.36231"
set "SDK_ROOT=E:\xcl-toolchain\sdk\c"
set "SDK_VER=10.0.28000.0"

if not exist "%MSVC_ROOT%\bin\Hostx64\x64\cl.exe" (
    echo [toolchain] cl.exe not found at "%MSVC_ROOT%\bin\Hostx64\x64" & exit /b 1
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

REM CMake writes these paths into its generated files unescaped, so a backslash
REM before 'x' ("\xcl-toolchain") is read as an escape and fails to parse.
REM Hand CMake forward slashes; keep the native form for cmd.
set "RC_EXE_FWD=%RC_EXE:\=/%"
set "MT_EXE_FWD=%MT_EXE:\=/%"

REM CMAKE_AR must be the library archiver, not the bare word "lib": CMake reads
REM a relative value as a path and looks for it inside the build folder.
set "AR_EXE=%MSVC_ROOT%\bin\Hostx64\x64\lib.exe"
if not exist "%AR_EXE%" (echo [toolchain] lib.exe not found at "%AR_EXE%" & exit /b 1)
set "AR_EXE_FWD=%AR_EXE:\=/%"

set "CMAKE_EXE=C:\Program Files\Microsoft Visual Studio\18\Insiders\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
set "NINJA_EXE=C:\Program Files\Microsoft Visual Studio\18\Insiders\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"

if not exist "%CMAKE_EXE%" (
    echo [toolchain] cmake.exe not found at "%CMAKE_EXE%" & exit /b 1
)
if not exist "%NINJA_EXE%" (
    echo [toolchain] ninja.exe not found at "%NINJA_EXE%" & exit /b 1
)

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
