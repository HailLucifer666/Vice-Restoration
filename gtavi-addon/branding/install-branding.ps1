# Installs the complete Vice Restoration look into a Kerosene install.
#   powershell -ExecutionPolicy Bypass -File install-branding.ps1 "F:\GTA VI\VODKA-073\mods"
#
# Additive only: it adds themes\vice_neon.ini and themes\vice_neon\ (banner,
# logo, background, selection, description and footer art) and points
# settings.ini's theme_file at the theme. It never replaces Kerosene's own
# banner.png. Previous copies and the previous settings.ini are backed up so a
# re-run is reversible.
param(
    [Parameter(Mandatory = $true)][string]$KeroseneRoot
)
$ErrorActionPreference = 'Stop'

$mods = (Resolve-Path -LiteralPath $KeroseneRoot).Path
$asi = Join-Path $mods 'Kerosene.asi'
if (-not (Test-Path -LiteralPath $asi)) {
    throw "not a mods folder (no Kerosene.asi): $mods"
}
$root = Join-Path $mods 'Kerosene'
$themes = Join-Path $root 'themes'
$settings = Join-Path $root 'settings.ini'
if (-not (Test-Path -LiteralPath $themes)) { throw "no themes folder under $root" }
if (-not (Test-Path -LiteralPath $settings)) { throw "no settings.ini under $root" }

# The menu writes settings.ini as it runs, and the library is locked while the
# game has it open. Writing under it would be silently overwritten.
try {
    $lock = [System.IO.File]::Open($asi, 'Open', 'ReadWrite', 'None')
    $lock.Dispose()
} catch {
    throw "close the game first: $asi is in use"
}

$srcIni = Join-Path $PSScriptRoot 'vice_neon.ini'
$srcAssets = Join-Path $PSScriptRoot 'vice_neon'
foreach ($f in @($srcIni, $srcAssets)) {
    if (-not (Test-Path -LiteralPath $f)) { throw "missing branding file: $f (run make-branding.ps1)" }
}
$assets = @(Get-ChildItem -LiteralPath $srcAssets -Filter '*.png')
if ($assets.Count -lt 6) { throw "expected 6 PNGs in $srcAssets, found $($assets.Count)" }

$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$backup = Join-Path $themes "branding-backup-$stamp"
$destIni = Join-Path $themes 'vice_neon.ini'
$destAssets = Join-Path $themes 'vice_neon'
$legacyBanner = Join-Path $themes 'vice_neon_banner.png'
if ((Test-Path -LiteralPath $destIni) -or (Test-Path -LiteralPath $destAssets) -or (Test-Path -LiteralPath $legacyBanner)) {
    New-Item -ItemType Directory -Force $backup | Out-Null
    if (Test-Path -LiteralPath $destIni) { Copy-Item -LiteralPath $destIni -Destination $backup }
    if (Test-Path -LiteralPath $destAssets) { Copy-Item -LiteralPath $destAssets -Destination $backup -Recurse }
    if (Test-Path -LiteralPath $legacyBanner) {
        Copy-Item -LiteralPath $legacyBanner -Destination $backup
        Remove-Item -LiteralPath $legacyBanner
    }
    Write-Host "previous branding backed up: $backup"
}

Copy-Item -LiteralPath $srcIni -Destination $destIni -Force
New-Item -ItemType Directory -Force $destAssets | Out-Null
foreach ($asset in $assets) {
    Copy-Item -LiteralPath $asset.FullName -Destination (Join-Path $destAssets $asset.Name) -Force
}

# Prove the copies, not the intent.
$pairs = @(@{ Src = $srcIni; Dst = $destIni })
foreach ($asset in $assets) {
    $pairs += @{ Src = $asset.FullName; Dst = (Join-Path $destAssets $asset.Name) }
}
foreach ($pair in $pairs) {
    $source = (Get-FileHash -LiteralPath $pair.Src -Algorithm SHA256).Hash
    $copy = (Get-FileHash -LiteralPath $pair.Dst -Algorithm SHA256).Hash
    if ($source -ne $copy) { throw "copy mismatch for $($pair.Dst)" }
}
Write-Host "installed: $destIni"
Write-Host "installed: $destAssets ($($assets.Count) PNGs, all hash-verified)"

# Preselect the theme. Kerosene stores the choice as theme_file; the README
# only documents the in-game picker, so this is written and then proven on the
# next launch, with the manual pick as the documented fallback.
Copy-Item -LiteralPath $settings -Destination "$settings.bak" -Force
$lines = [System.IO.File]::ReadAllLines($settings)
$found = $false
$holiday = $false
for ($i = 0; $i -lt $lines.Length; $i++) {
    if ($lines[$i] -match '^\s*theme_file\s*=') {
        $lines[$i] = 'theme_file = vice_neon.ini'
        $found = $true
    }
    if ($lines[$i] -match '^\s*holiday_2026\s*=') {
        $lines[$i] = 'holiday_2026=1'
        $holiday = $true
    }
}
if (-not $found) { $lines = $lines + 'theme_file = vice_neon.ini' }
# Kerosene 0.10.2 forces its Christmas accent when this key is absent, AFTER
# reading theme_file. Without it every fresh install falls back to stock.
if (-not $holiday) { $lines = $lines + 'holiday_2026=1' }
[System.IO.File]::WriteAllLines($settings, $lines)
Write-Host "settings.ini: theme_file = vice_neon.ini, holiday_2026=1 (backup: $settings.bak)"

Write-Host ""
Write-Host "Next launch should open already branded. If it does not, pick it once:"
Write-Host "  F4 > Menu Settings > Accent Color > Vice Neon (Reload Themes if unlisted)"
Write-Host "Rollback: delete themes\vice_neon.ini + themes\vice_neon\,"
Write-Host "then restore $settings.bak over settings.ini."
