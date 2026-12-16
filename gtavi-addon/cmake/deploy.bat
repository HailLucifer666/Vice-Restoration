@echo off
rem ---------------------------------------------------------------------------
rem Stage GTAVI-Restoration.asi and its two data files, and verify what landed.
rem
rem   cmake\deploy.bat                          stage into build\stage
rem   cmake\deploy.bat --stage <dir>            stage elsewhere
rem   cmake\deploy.bat --install <larp-mods> --yes
rem        copy into Larp\mods, the folder that holds Kerosene.asi and
rem        ViceHook.dll. Writes outside this project, so it needs the explicit
rem        --yes. CSVs go first, the ASI last; a failure restores the prior
rem        payload and never deletes the addon folder.
rem   cmake\deploy.bat --self-test              disposable-tree checks
rem
rem The layout matches docs/DEPLOY.md: the ASI beside Kerosene.asi, the CSVs in
rem Kerosene\addons\<id>\. Staging never removes a file it did not create.
rem ---------------------------------------------------------------------------
setlocal EnableDelayedExpansion

set "ROOT=%~dp0.."
set "ADDON_ID=com.classicgta.gtavi-restoration"
set "ASI=%ROOT%\build\dist\GTAVI-Restoration.asi"
set "SRC_DATA=%ROOT%\data\leonida"
set "STAGE=%ROOT%\build\stage"
set "INSTALL_ROOT="
set "CONFIRM="
set "SELF_TEST="
set "ALLOW_STALE="

:parse
if "%~1"=="" goto dispatch
if /I "%~1"=="--stage" (set "STAGE=%~2" & shift & shift & goto parse)
if /I "%~1"=="--install" (set "INSTALL_ROOT=%~2" & shift & shift & goto parse)
if /I "%~1"=="--asi" (set "ASI=%~2" & shift & shift & goto parse)
if /I "%~1"=="--data" (set "SRC_DATA=%~2" & shift & shift & goto parse)
if /I "%~1"=="--yes" (set "CONFIRM=1" & shift & goto parse)
if /I "%~1"=="--self-test" (set "SELF_TEST=1" & shift & goto parse)
if /I "%~1"=="--allow-stale" (set "ALLOW_STALE=1" & shift & goto parse)
echo [FAIL] unknown argument: %~1
exit /b 2

:dispatch
if defined SELF_TEST goto selftest
call :stage "%STAGE%"
if errorlevel 1 exit /b 1
if defined INSTALL_ROOT (
    if not defined CONFIRM (
        echo [FAIL] --install writes outside this project and needs --yes.
        exit /b 2
    )
    call :install "%INSTALL_ROOT%"
    if errorlevel 1 exit /b 1
) else (
    echo [PASS] staged at %STAGE%
)
exit /b 0

rem ---- stage ----------------------------------------------------------------
:stage
set "TARGET=%~1"
if not exist "%ASI%" (
    echo [FAIL] missing ASI: %ASI%
    exit /b 1
)
if not exist "%SRC_DATA%\locations.csv" (
    echo [FAIL] missing %SRC_DATA%\locations.csv
    exit /b 1
)
if not exist "%SRC_DATA%\catalogue.csv" (
    echo [FAIL] missing %SRC_DATA%\catalogue.csv
    exit /b 1
)

if not defined ALLOW_STALE (
    set "PS_ASI=%ASI%"
    set "PS_ROOT=%ROOT%"
    powershell -NoProfile -ExecutionPolicy Bypass -Command "$root = $env:PS_ROOT; $asi = $env:PS_ASI; $newest = Get-ChildItem -LiteralPath (Join-Path $root 'src'),(Join-Path $root 'data') -Recurse -File | Measure-Object LastWriteTimeUtc -Maximum; if ((Get-Item -LiteralPath $asi).LastWriteTimeUtc -lt $newest.Maximum) { exit 1 }"
    if errorlevel 1 (
        echo [FAIL] the ASI is older than the source; run cmake\build.bat first
        exit /b 1
    )
)

rem Hash the SOURCES before copying. A manifest built from the destination
rem proves only that the destination did not change between two reads; these
rem values prove the copy matches what was meant to ship.
call :hash "%ASI%"
if errorlevel 1 exit /b 1
set "S_ASI=!HASH!"
call :hash "%SRC_DATA%\locations.csv"
if errorlevel 1 exit /b 1
set "S_LOC=!HASH!"
call :hash "%SRC_DATA%\catalogue.csv"
if errorlevel 1 exit /b 1
set "S_CAT=!HASH!"
set "H_ASI=!S_ASI!"
set "H_LOC=!S_LOC!"
set "H_CAT=!S_CAT!"

if not exist "%TARGET%\Kerosene\addons\%ADDON_ID%" mkdir "%TARGET%\Kerosene\addons\%ADDON_ID%"
if not exist "%TARGET%\Kerosene\addons\%ADDON_ID%" (
    echo [FAIL] cannot create %TARGET%
    exit /b 1
)

copy /Y "%ASI%" "%TARGET%\GTAVI-Restoration.asi" >nul || (
    echo [FAIL] could not copy the ASI
    exit /b 1
)
copy /Y "%SRC_DATA%\locations.csv" "%TARGET%\Kerosene\addons\%ADDON_ID%\locations.csv" >nul || (
    echo [FAIL] could not copy locations.csv
    exit /b 1
)
copy /Y "%SRC_DATA%\catalogue.csv" "%TARGET%\Kerosene\addons\%ADDON_ID%\catalogue.csv" >nul || (
    echo [FAIL] could not copy catalogue.csv
    exit /b 1
)

echo !S_ASI! *GTAVI-Restoration.asi>"%TARGET%\manifest.txt"
echo !S_LOC! *Kerosene\addons\%ADDON_ID%\locations.csv>>"%TARGET%\manifest.txt"
echo !S_CAT! *Kerosene\addons\%ADDON_ID%\catalogue.csv>>"%TARGET%\manifest.txt"

call :verify "%TARGET%"
if errorlevel 1 (
    echo [FAIL] staged files do not match the manifest
    exit /b 1
)
exit /b 0

rem ---- verify ---------------------------------------------------------------
:verify
set "TARGET=%~1"
set "BAD=0"
for /f "usebackq tokens=1,* delims=* " %%A in ("%TARGET%\manifest.txt") do (
    call :hash "%TARGET%\%%B"
    if /I not "!HASH!"=="%%A" (
        echo [FAIL] hash mismatch: %%B
        set "BAD=1"
    )
)
exit /b !BAD!

rem ---- hash -----------------------------------------------------------------
:hash
set "HASH="
for /f "usebackq tokens=*" %%H in (`certutil -hashfile "%~1" SHA256 ^| findstr /r "^[0-9a-fA-F][0-9a-fA-F]"`) do (
    if not defined HASH set "HASH=%%H"
)
if defined HASH set "HASH=!HASH: =!"
if not defined HASH (
    echo [FAIL] cannot hash %~1
    exit /b 1
)
exit /b 0

rem ---- install (opt-in) -----------------------------------------------------
:install
set "DEST=%~1"
rem The destination is Larp\mods, the folder that holds Kerosene.asi and
rem ViceHook.dll. Passing the Larp root used to land the ASI one level too high,
rem where ViceHook never looks, and still print PASS. Both files are required:
rem the one-file case (a folder with only one of them) is not the pinned layout.
if not exist "%DEST%\Kerosene.asi" goto wrong_root
if not exist "%DEST%\ViceHook.dll" goto wrong_root
goto root_ok

:wrong_root
echo [FAIL] --install destination is not Larp\mods: needs both Kerosene.asi and ViceHook.dll in %DEST%
exit /b 1

:root_ok
set "STAMP=%RANDOM%%RANDOM%"
set "BAK=%DEST%\.restoration-backup\%STAMP%"

rem Back up before creating or writing anything in the destination. A failed
rem backup aborts here with the destination payload untouched.
if not exist "%BAK%\Kerosene\addons\%ADDON_ID%" mkdir "%BAK%\Kerosene\addons\%ADDON_ID%" 2>nul
if not exist "%BAK%\Kerosene\addons\%ADDON_ID%" (
    echo [FAIL] could not back up the existing payload; nothing was changed
    exit /b 1
)

set "NEW_ASI=1"
set "NEW_LOC=1"
set "NEW_CAT=1"
set "B_ASI="
set "B_LOC="
set "B_CAT="

if not exist "%DEST%\GTAVI-Restoration.asi" goto no_old_asi
set "NEW_ASI=0"
copy /Y "%DEST%\GTAVI-Restoration.asi" "%BAK%\" >nul
if errorlevel 1 (
    echo [FAIL] could not back up the existing payload; nothing was changed
    exit /b 1
)
call :hash "%BAK%\GTAVI-Restoration.asi"
if errorlevel 1 (
    echo [FAIL] could not back up the existing payload; nothing was changed
    exit /b 1
)
set "B_ASI=!HASH!"
:no_old_asi

if not exist "%DEST%\Kerosene\addons\%ADDON_ID%\locations.csv" goto no_old_loc
set "NEW_LOC=0"
copy /Y "%DEST%\Kerosene\addons\%ADDON_ID%\locations.csv" "%BAK%\Kerosene\addons\%ADDON_ID%\" >nul
if errorlevel 1 (
    echo [FAIL] could not back up the existing payload; nothing was changed
    exit /b 1
)
call :hash "%BAK%\Kerosene\addons\%ADDON_ID%\locations.csv"
if errorlevel 1 (
    echo [FAIL] could not back up the existing payload; nothing was changed
    exit /b 1
)
set "B_LOC=!HASH!"
:no_old_loc

if not exist "%DEST%\Kerosene\addons\%ADDON_ID%\catalogue.csv" goto no_old_cat
set "NEW_CAT=0"
copy /Y "%DEST%\Kerosene\addons\%ADDON_ID%\catalogue.csv" "%BAK%\Kerosene\addons\%ADDON_ID%\" >nul
if errorlevel 1 (
    echo [FAIL] could not back up the existing payload; nothing was changed
    exit /b 1
)
call :hash "%BAK%\Kerosene\addons\%ADDON_ID%\catalogue.csv"
if errorlevel 1 (
    echo [FAIL] could not back up the existing payload; nothing was changed
    exit /b 1
)
set "B_CAT=!HASH!"
:no_old_cat

if not exist "%DEST%\Kerosene\addons\%ADDON_ID%" mkdir "%DEST%\Kerosene\addons\%ADDON_ID%" 2>nul
if not exist "%DEST%\Kerosene\addons\%ADDON_ID%" goto install_failed

rem CSVs first, ASI last: a half-installed addon with stale data is worse than
rem one that never loaded.
copy /Y "%STAGE%\Kerosene\addons\%ADDON_ID%\locations.csv" "%DEST%\Kerosene\addons\%ADDON_ID%\" >nul || goto install_failed
copy /Y "%STAGE%\Kerosene\addons\%ADDON_ID%\catalogue.csv" "%DEST%\Kerosene\addons\%ADDON_ID%\" >nul || goto install_failed
copy /Y "%STAGE%\GTAVI-Restoration.asi" "%DEST%\" >nul || goto install_failed

call :hash "%DEST%\GTAVI-Restoration.asi"
if errorlevel 1 goto install_failed
set "C_ASI=!HASH!"
call :hash "%DEST%\Kerosene\addons\%ADDON_ID%\locations.csv"
set "C_LOC=!HASH!"
call :hash "%DEST%\Kerosene\addons\%ADDON_ID%\catalogue.csv"
set "C_CAT=!HASH!"
if /I "!C_ASI!"=="!H_ASI!" if /I "!C_LOC!"=="!H_LOC!" if /I "!C_CAT!"=="!H_CAT!" goto install_ok
goto install_failed

:install_ok
echo [PASS] installed to %DEST% (backup in %BAK%)
exit /b 0

:install_failed
echo [FAIL] install failed; restoring the previous payload
set "ROLLBACK_BAD=0"
call :restore_asi
if errorlevel 1 set "ROLLBACK_BAD=1"
call :restore_loc
if errorlevel 1 set "ROLLBACK_BAD=1"
call :restore_cat
if errorlevel 1 set "ROLLBACK_BAD=1"
if "!ROLLBACK_BAD!"=="1" (
    echo [FAIL] rollback verification failed; inspect %DEST%
    exit /b 1
)
echo [PASS] previous payload verified after rollback
exit /b 1

:restore_asi
if "!NEW_ASI!"=="1" goto restore_asi_new
if not exist "%BAK%\GTAVI-Restoration.asi" exit /b 1
copy /Y "%BAK%\GTAVI-Restoration.asi" "%DEST%\" >nul
if errorlevel 1 exit /b 1
call :hash "%DEST%\GTAVI-Restoration.asi"
if errorlevel 1 exit /b 1
if /I not "!HASH!"=="!B_ASI!" exit /b 1
exit /b 0
:restore_asi_new
if exist "%DEST%\GTAVI-Restoration.asi" del /f /q "%DEST%\GTAVI-Restoration.asi" >nul
if exist "%DEST%\GTAVI-Restoration.asi" exit /b 1
exit /b 0

:restore_loc
if "!NEW_LOC!"=="1" goto restore_loc_new
if not exist "%BAK%\Kerosene\addons\%ADDON_ID%\locations.csv" exit /b 1
copy /Y "%BAK%\Kerosene\addons\%ADDON_ID%\locations.csv" "%DEST%\Kerosene\addons\%ADDON_ID%\" >nul
if errorlevel 1 exit /b 1
call :hash "%DEST%\Kerosene\addons\%ADDON_ID%\locations.csv"
if errorlevel 1 exit /b 1
if /I not "!HASH!"=="!B_LOC!" exit /b 1
exit /b 0
:restore_loc_new
if exist "%DEST%\Kerosene\addons\%ADDON_ID%\locations.csv" del /f /q "%DEST%\Kerosene\addons\%ADDON_ID%\locations.csv" >nul
if exist "%DEST%\Kerosene\addons\%ADDON_ID%\locations.csv" exit /b 1
exit /b 0

:restore_cat
if "!NEW_CAT!"=="1" goto restore_cat_new
if not exist "%BAK%\Kerosene\addons\%ADDON_ID%\catalogue.csv" exit /b 1
copy /Y "%BAK%\Kerosene\addons\%ADDON_ID%\catalogue.csv" "%DEST%\Kerosene\addons\%ADDON_ID%\" >nul
if errorlevel 1 exit /b 1
call :hash "%DEST%\Kerosene\addons\%ADDON_ID%\catalogue.csv"
if errorlevel 1 exit /b 1
if /I not "!HASH!"=="!B_CAT!" exit /b 1
exit /b 0
:restore_cat_new
if exist "%DEST%\Kerosene\addons\%ADDON_ID%\catalogue.csv" del /f /q "%DEST%\Kerosene\addons\%ADDON_ID%\catalogue.csv" >nul
if exist "%DEST%\Kerosene\addons\%ADDON_ID%\catalogue.csv" exit /b 1
exit /b 0

rem ---- self-test ------------------------------------------------------------
:selftest
set "TESTROOT=%ROOT%\build\deploy-test"
rmdir /s /q "%TESTROOT%" 2>nul
mkdir "%TESTROOT%\stage\Kerosene\addons\%ADDON_ID%" 2>nul
if not exist "%TESTROOT%\stage\Kerosene\addons\%ADDON_ID%" (
    echo [FAIL] selftest: cannot create %TESTROOT%
    exit /b 1
)
echo SENTINEL>"%TESTROOT%\stage\Kerosene\addons\%ADDON_ID%\garage.dat"

set "ASI_SAVED=%ASI%"
set "STAGE_SAVED=%STAGE%"
set "STAGE=%TESTROOT%\stage"
set "ALLOW_STALE=1"

call :stage "%STAGE%"
if errorlevel 1 (
    echo [FAIL] selftest: staging failed
    goto selftest_end
)
if not exist "%STAGE%\Kerosene\addons\%ADDON_ID%\garage.dat" (
    echo [FAIL] selftest: staging deleted a save file it did not create
    goto selftest_end
)

call :stage "%STAGE%"
if errorlevel 1 (
    echo [FAIL] selftest: repeat staging failed
    goto selftest_end
)

echo TAMPER>>"%STAGE%\GTAVI-Restoration.asi"
call :verify "%STAGE%"
if not errorlevel 1 (
    echo [FAIL] selftest: a tampered payload verified
    goto selftest_end
)
call :stage "%STAGE%"
if errorlevel 1 (
    echo [FAIL] selftest: restage after tamper failed
    goto selftest_end
)

rem A manifest of nonsense must fail: this proves :verify is not comparing the
rem destination with itself.
echo 0000000000000000000000000000000000000000000000000000000000000000 *GTAVI-Restoration.asi>"%STAGE%\manifest.txt"
call :verify "%STAGE%"
if not errorlevel 1 (
    echo [FAIL] selftest: a wrong manifest verified
    goto selftest_end
)
call :stage "%STAGE%"
if errorlevel 1 (
    echo [FAIL] selftest: restage after wrong manifest failed
    goto selftest_end
)

rem Stale build: an ASI older than src/ or data/ must be refused.
set "OLD_ASI=%TESTROOT%\old.asi"
copy /Y "%ASI_SAVED%" "%OLD_ASI%" >nul
set "PS_OLD=%OLD_ASI%"
powershell -NoProfile -ExecutionPolicy Bypass -Command "$p = $env:PS_OLD; (Get-Item -LiteralPath $p).LastWriteTime = (Get-Date).AddDays(-2)"
set "ASI=%OLD_ASI%"
set "ALLOW_STALE="
call :stage "%TESTROOT%\stale-stage"
set "STALE_CODE=%ERRORLEVEL%"
set "ASI=%ASI_SAVED%"
set "ALLOW_STALE=1"
if "%STALE_CODE%"=="0" (
    echo [FAIL] selftest: an ASI older than the source was staged
    goto selftest_end
)

rem Apostrophe in the ASI path: the PowerShell staleness check must read the
rem path from the environment instead of a single-quoted command string.
set "APOS=%TESTROOT%\o'brien"
mkdir "%APOS%" 2>nul
copy /Y "%ASI_SAVED%" "%APOS%\GTAVI-Restoration.asi" >nul
set "APOS_ASI=%APOS%\GTAVI-Restoration.asi"
set "PS_APOS=%APOS_ASI%"
powershell -NoProfile -ExecutionPolicy Bypass -Command "$p = $env:PS_APOS; (Get-Item -LiteralPath $p).LastWriteTime = (Get-Date)"
set "ASI=%APOS_ASI%"
set "ALLOW_STALE="
call :stage "%TESTROOT%\apos-stage"
set "STAGE_CODE=%ERRORLEVEL%"
set "ASI=%ASI_SAVED%"
set "ALLOW_STALE=1"
if not "%STAGE_CODE%"=="0" (
    echo [FAIL] selftest: apostrophe in the ASI path broke staging
    goto selftest_end
)

rem Install rollback: a directory where the ASI must go forces the copy to fail
rem after both CSVs are in place. Rollback must remove the files it created and
rem leave the blocking directory alone.
set "DEST=%TESTROOT%\install-dest"
mkdir "%DEST%\GTAVI-Restoration.asi" 2>nul
rem A real Larp\mods has both; the guard must not fire here.
echo dummy>"%DEST%\Kerosene.asi"
echo dummy>"%DEST%\ViceHook.dll"
call :install "%DEST%"
if not errorlevel 1 (
    echo [FAIL] selftest: install reported success with a blocked ASI path
    goto selftest_end
)
if exist "%DEST%\Kerosene\addons\%ADDON_ID%\locations.csv" (
    echo [FAIL] selftest: failed install left a newly created CSV behind
    goto selftest_end
)

rem A destination that is not Larp\mods (no Kerosene.asi or ViceHook.dll) must
rem be refused before the first mkdir, not reported as a successful install.
set "DEST=%TESTROOT%\wrong-root"
mkdir "%DEST%" 2>nul
call :install "%DEST%"
if not errorlevel 1 (
    echo [FAIL] selftest: install accepted a folder that is not Larp\mods
    goto selftest_end
)
if exist "%DEST%\Kerosene" (
    echo [FAIL] selftest: refused install still created folders
    goto selftest_end
)

rem One of the two host files is not the pinned layout either: a folder with only
rem Kerosene.asi is still not Larp\mods and must be refused.
set "DEST=%TESTROOT%\half-root"
mkdir "%DEST%" 2>nul
echo dummy>"%DEST%\Kerosene.asi"
call :install "%DEST%"
if not errorlevel 1 (
    echo [FAIL] selftest: install accepted a folder with only one host file
    goto selftest_end
)

rem A blocked backup path must abort before touching the destination payload.
set "DEST=%TESTROOT%\backup-fail"
mkdir "%DEST%\Kerosene\addons\%ADDON_ID%" 2>nul
echo dummy>"%DEST%\Kerosene.asi"
echo dummy>"%DEST%\ViceHook.dll"
echo OLDASI>"%DEST%\GTAVI-Restoration.asi"
echo OLD-LOC>"%DEST%\Kerosene\addons\%ADDON_ID%\locations.csv"
type nul>"%DEST%\.restoration-backup"
call :install "%DEST%"
if not errorlevel 1 (
    echo [FAIL] selftest: install proceeded when the backup path was blocked
    goto selftest_end
)
findstr /C:"OLDASI" "%DEST%\GTAVI-Restoration.asi" >nul
if errorlevel 1 (
    echo [FAIL] selftest: failed backup touched the existing ASI
    goto selftest_end
)
findstr /C:"OLD-LOC" "%DEST%\Kerosene\addons\%ADDON_ID%\locations.csv" >nul
if errorlevel 1 (
    echo [FAIL] selftest: failed backup touched the existing CSV
    goto selftest_end
)
if exist "%DEST%\Kerosene\addons\%ADDON_ID%\catalogue.csv" (
    echo [FAIL] selftest: failed backup created a catalogue
    goto selftest_end
)

rem Rollback verification: restore the recorded backups and hash-check them.
set "DEST=%TESTROOT%\rollback-dest"
set "BAK=%TESTROOT%\rollback-bak"
mkdir "%DEST%\Kerosene\addons\%ADDON_ID%" 2>nul
mkdir "%BAK%\Kerosene\addons\%ADDON_ID%" 2>nul
echo OLDASI>"%DEST%\GTAVI-Restoration.asi"
echo OLD-LOC>"%DEST%\Kerosene\addons\%ADDON_ID%\locations.csv"
echo OLD-CAT>"%DEST%\Kerosene\addons\%ADDON_ID%\catalogue.csv"
copy /Y "%DEST%\GTAVI-Restoration.asi" "%BAK%\" >nul
copy /Y "%DEST%\Kerosene\addons\%ADDON_ID%\locations.csv" "%BAK%\Kerosene\addons\%ADDON_ID%\" >nul
copy /Y "%DEST%\Kerosene\addons\%ADDON_ID%\catalogue.csv" "%BAK%\Kerosene\addons\%ADDON_ID%\" >nul
call :hash "%BAK%\GTAVI-Restoration.asi"
set "B_ASI=!HASH!"
call :hash "%BAK%\Kerosene\addons\%ADDON_ID%\locations.csv"
set "B_LOC=!HASH!"
call :hash "%BAK%\Kerosene\addons\%ADDON_ID%\catalogue.csv"
set "B_CAT=!HASH!"
set "NEW_ASI=0"
set "NEW_LOC=0"
set "NEW_CAT=0"
call :install_failed
if not errorlevel 1 (
    echo [FAIL] selftest: rollback path reported success
    goto selftest_end
)
findstr /C:"OLDASI" "%DEST%\GTAVI-Restoration.asi" >nul
if errorlevel 1 (
    echo [FAIL] selftest: rollback did not restore the ASI
    goto selftest_end
)

set "ASI=%TESTROOT%\does-not-exist.asi"
call :stage "%TESTROOT%\missing"
set "MISSING_CODE=%ERRORLEVEL%"
set "ASI=%ASI_SAVED%"
if "%MISSING_CODE%"=="0" (
    echo [FAIL] selftest: a missing ASI was accepted
    goto selftest_end
)

echo [PASS] deploy self-test: sentinel kept, repeat ok, tamper caught, wrong root, half root, backup failure, apostrophe path, rollback verification, missing input refused
set "STAGE=%STAGE_SAVED%"
exit /b 0

:selftest_end
set "STAGE=%STAGE_SAVED%"
exit /b 1
