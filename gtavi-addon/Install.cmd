@echo off
rem Installs Vice Restoration into your mods folder.
rem   Drag the mods folder (the one holding your menu host's .asi and
rem   ViceHook.dll) onto this file, or run:
rem     Install.cmd -Mods "<...>\mods"
rem     Install.cmd -Mods "<...>\mods" -SkipTheme
rem     Install.cmd -SelfTest
setlocal
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install.ps1" %*
exit /b %ERRORLEVEL%
