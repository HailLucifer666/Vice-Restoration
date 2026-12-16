@echo off
rem Builds the player release zip at build\release\ViceRestoration-v<version>.zip
rem   cmake\package.bat
setlocal
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0package.ps1" %*
exit /b %ERRORLEVEL%
