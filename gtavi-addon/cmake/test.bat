@echo off
rem Builds and runs the headless test suite.
rem   cmake\test.bat
rem Exits 0 only when every test passes, so it can gate a commit.
setlocal EnableDelayedExpansion
cd /d "%~dp0.."

call "%~dp0toolchain-env.bat"
if errorlevel 1 (echo Tests stopped: toolchain missing. & exit /b 1)

"%CMAKE_EXE%" -S . -B build -G Ninja ^
    -DCMAKE_BUILD_TYPE=Release ^
    -DCMAKE_MAKE_PROGRAM="%NINJA_EXE%" ^
    -DCMAKE_CXX_COMPILER=cl ^
    -DCMAKE_AR="%AR_EXE_FWD%" ^
    -DCMAKE_RC_COMPILER="%RC_EXE_FWD%" ^
    -DCMAKE_MT="%MT_EXE_FWD%" >nul
if errorlevel 1 (echo Configure failed. & exit /b 1)

"%CMAKE_EXE%" --build build --target gtavi_tests
if errorlevel 1 (echo Test build failed. & exit /b 1)

echo.
build\dist\gtavi_tests.exe
exit /b %ERRORLEVEL%
