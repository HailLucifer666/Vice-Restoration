# Builds the player release zip: build\release\ViceRestoration-v<version>.zip
#
#   powershell -ExecutionPolicy Bypass -File cmake\package.ps1
#   cmake\package.bat
$ErrorActionPreference = 'Stop'
$AddonId = 'com.classicgta.gtavi-restoration'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path

$coreText = [System.IO.File]::ReadAllText((Join-Path $root 'src\addon_core.cpp'))
if ($coreText -notmatch 'Instance::kVersion\s*=\s*"([^"]+)"') {
    throw 'could not read kVersion from src\addon_core.cpp'
}
$version = $Matches[1]

$asi = Join-Path $root 'build\dist\GTAVI-Restoration.asi'
if (-not (Test-Path -LiteralPath $asi -PathType Leaf)) {
    throw "missing ASI: $asi (run cmake\build.bat first)"
}
$newest = Get-ChildItem -LiteralPath (Join-Path $root 'src'), (Join-Path $root 'data') -Recurse -File |
    Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
if ((Get-Item -LiteralPath $asi).LastWriteTimeUtc -lt $newest.LastWriteTimeUtc) {
    throw 'the ASI is older than the source; run cmake\build.bat first'
}

$locations = Join-Path $root 'data\leonida\locations.csv'
$catalogue = Join-Path $root 'data\leonida\catalogue.csv'
$themeIni = Join-Path $root 'branding\vice_neon.ini'
$themeDir = Join-Path $root 'branding\vice_neon'
$installPs1 = Join-Path $root 'install.ps1'
$installCmd = Join-Path $root 'Install.cmd'
foreach ($required in @($locations, $catalogue, $themeIni, $installPs1, $installCmd)) {
    if (-not (Test-Path -LiteralPath $required -PathType Leaf)) {
        throw "missing release input: $required"
    }
}
$themePngs = @(Get-ChildItem -LiteralPath $themeDir -Filter '*.png' -File)
if ($themePngs.Count -lt 6) {
    throw "expected 6 PNGs in $themeDir, found $($themePngs.Count)"
}

$releaseRoot = Join-Path $root 'build\release'
$releaseDir = Join-Path $releaseRoot "ViceRestoration-v$version"
if (Test-Path -LiteralPath $releaseDir) {
    Remove-Item -LiteralPath $releaseDir -Recurse -Force
}
$payload = Join-Path $releaseDir 'mods'
$addonDir = Join-Path $payload "addons\$AddonId"
$themeDest = Join-Path $payload 'themes\vice_neon'
New-Item -ItemType Directory -Force $addonDir | Out-Null
New-Item -ItemType Directory -Force $themeDest | Out-Null

Copy-Item -LiteralPath $asi -Destination (Join-Path $payload 'GTAVI-Restoration.asi') -Force
Copy-Item -LiteralPath $locations -Destination (Join-Path $addonDir 'locations.csv') -Force
Copy-Item -LiteralPath $catalogue -Destination (Join-Path $addonDir 'catalogue.csv') -Force
Copy-Item -LiteralPath $themeIni -Destination (Join-Path $payload 'themes\vice_neon.ini') -Force
foreach ($png in $themePngs) {
    Copy-Item -LiteralPath $png.FullName -Destination (Join-Path $themeDest $png.Name) -Force
}
Copy-Item -LiteralPath $installPs1 -Destination (Join-Path $releaseDir 'install.ps1') -Force
Copy-Item -LiteralPath $installCmd -Destination (Join-Path $releaseDir 'Install.cmd') -Force

$readmeText = @'
Vice Restoration v__VERSION__
============================

Classic GTA sandbox rules for GTA VI 1.0.2.1: instant car theft, classic
wanted and Pay 'n' Spray, garages, a 12-model car shop with delivery and
insurance, Blackjack, stocks, and the addon's own Mod Wallet, on its own page
in your F4 menu host.

Requirements
------------
- GTA VI Xbox Series build 1.0.2.1 on PC
- Host layer: Vodka or Larp / LarpCity
- ViceHook 0.3.2 (shipped with your menu host zip)
- F4 menu host (tested 0.10.2-alpha; newer builds compatible)

Install
-------
1. Close the game and your host layer.
2. Drag your mods folder (the one holding your menu host's .asi and
   ViceHook.dll) onto Install.cmd, or run:

   powershell -ExecutionPolicy Bypass -File install.ps1 -Mods "<...>\mods"

   Add -SkipTheme to install the addon without the Vice Neon theme.
   The installer refuses a folder that is not a host mods folder and refuses
   while the game is holding the files.
3. Start the game, load in, press F4, open Addons > Vice Restoration.
   If the menu header still looks stock, pick the theme once:
   F4 > Menu Settings > Accent Color > Vice Neon (Reload Themes if unlisted).

What it installs
----------------
- mods\GTAVI-Restoration.asi
- mods\<host>\addons\com.classicgta.gtavi-restoration\locations.csv
- mods\<host>\addons\com.classicgta.gtavi-restoration\catalogue.csv
- mods\<host>\themes\vice_neon.ini and themes\vice_neon\*.png (unless -SkipTheme)
- settings.ini gets theme_file = vice_neon.ini and holiday_2026=1 (backup:
  settings.ini.bak)

The ASI alone loads, but the garage and car shop stay disabled without the two
CSV files.

Uninstall
---------
Delete mods\GTAVI-Restoration.asi and
mods\<host>\addons\com.classicgta.gtavi-restoration\.
For the theme, delete themes\vice_neon.ini and themes\vice_neon\ and restore
settings.ini.bak.

Known limits on build 1.0.2.1
-----------------------------
- Some natives are absent; affected rows are badged N/A with the reason.
  Pocket Arsenal cannot grant on this build.
- A vehicle delivery may be refused on some builds; the log names the cause.

Licence: GPL-3.0. Story Mode / offline only. No game files, no ripped assets.
Unofficial fan project; not affiliated with Rockstar Games or Take-Two
Interactive.
'@
$readmeText = $readmeText.Replace('__VERSION__', $version)
$utf8 = New-Object System.Text.UTF8Encoding($false)
[System.IO.File]::WriteAllText((Join-Path $releaseDir 'README.txt'), $readmeText, $utf8)

function Assert-SameHash([string]$Source, [string]$Destination) {
    $sourceHash = (Get-FileHash -LiteralPath $Source -Algorithm SHA256).Hash
    $destHash = (Get-FileHash -LiteralPath $Destination -Algorithm SHA256).Hash
    if ($sourceHash -ne $destHash) { throw "packaged copy mismatch: $Destination" }
}
Assert-SameHash $asi (Join-Path $payload 'GTAVI-Restoration.asi')
Assert-SameHash $locations (Join-Path $addonDir 'locations.csv')
Assert-SameHash $catalogue (Join-Path $addonDir 'catalogue.csv')
Assert-SameHash $themeIni (Join-Path $payload 'themes\vice_neon.ini')
foreach ($png in $themePngs) {
    Assert-SameHash $png.FullName (Join-Path $themeDest $png.Name)
}

$zip = Join-Path $releaseRoot "ViceRestoration-v$version.zip"
if (Test-Path -LiteralPath $zip) { Remove-Item -LiteralPath $zip -Force }
Compress-Archive -Path (Join-Path $releaseDir '*') -DestinationPath $zip -Force
$zipHash = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash
Write-Host "packaged: $releaseDir"
Write-Host "zip:      $zip"
Write-Host "SHA-256:  $zipHash"
