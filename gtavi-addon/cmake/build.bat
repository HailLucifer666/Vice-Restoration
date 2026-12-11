@echo off
rem Builds GTAVI-Restoration.asi into build\dist\.
rem   cmake\build.bat        release build
rem   cmake\build.bat clean  wipe the build folder first
setlocal EnableDelayedExpansion
cd /d "%~dp0.."

call "%~dp0toolchain-env.bat"
if errorlevel 1 (echo Build stopped: toolchain missing. & exit /b 1)

if /I "%~1"=="clean" (
    if exist build (rmdir /s /q build & echo Cleaned build\)
)

if not exist build\CMakeCache.txt (
    echo [configure] cmake -G Ninja
    "%CMAKE_EXE%" -S . -B build -G Ninja ^
        -DCMAKE_BUILD_TYPE=Release ^
        -DCMAKE_MAKE_PROGRAM="%NINJA_EXE%" ^
        -DCMAKE_CXX_COMPILER=cl ^
        -DCMAKE_AR="%AR_EXE_FWD%" ^
        -DCMAKE_RC_COMPILER="%RC_EXE_FWD%" ^
        -DCMAKE_MT="%MT_EXE_FWD%"
    if errorlevel 1 (echo Configure failed. & exit /b 1)
)

echo [build]
"%CMAKE_EXE%" --build build --config Release
if errorlevel 1 (echo Build failed. & exit /b 1)

echo.
echo Built:
dir /b build\dist\*.asi 2>nul
exit /b 0
