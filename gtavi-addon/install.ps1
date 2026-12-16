# Installs Vice Restoration into a GTA VI mods folder.
#
#   powershell -ExecutionPolicy Bypass -File install.ps1 -Mods "<...>\mods"
#   Install.cmd                          then drag your mods folder onto it
#
# The mods folder is the one that holds your menu host's .asi and ViceHook.dll.
# The installer validates that layout, copies GTAVI-Restoration.asi beside the
# host .asi, copies both CSVs into the host's addons\com.classicgta.gtavi-restoration\
# folder, hash-verifies every copy, and (unless -SkipTheme) installs the Vice
# Neon theme with settings.ini backed up first.
param(
    [Parameter(Position = 0)][string]$Mods,
    [switch]$SkipTheme,
    [switch]$SelfTest
)
$ErrorActionPreference = 'Stop'
$AddonId = 'com.classicgta.gtavi-restoration'

function Get-Sha256([string]$Path) {
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
}

function Resolve-Payload {
    $root = $PSScriptRoot
    $packaged = Join-Path $root 'mods'
    if (Test-Path -LiteralPath (Join-Path $packaged 'GTAVI-Restoration.asi')) {
        return @{
            Asi          = Join-Path $packaged 'GTAVI-Restoration.asi'
            LocationsCsv = Join-Path $packaged "addons\$AddonId\locations.csv"
            CatalogueCsv = Join-Path $packaged "addons\$AddonId\catalogue.csv"
            ThemeIni     = Join-Path $packaged 'themes\vice_neon.ini'
            ThemeDir     = Join-Path $packaged 'themes\vice_neon'
        }
    }
    return @{
        Asi          = Join-Path $root 'build\dist\GTAVI-Restoration.asi'
        LocationsCsv = Join-Path $root 'data\leonida\locations.csv'
        CatalogueCsv = Join-Path $root 'data\leonida\catalogue.csv'
        ThemeIni     = Join-Path $root 'branding\vice_neon.ini'
        ThemeDir     = Join-Path $root 'branding\vice_neon'
    }
}

function Assert-FileExists([string]$Path, [string]$Hint) {
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        throw "missing installer payload file: $Path ($Hint)"
    }
}

function Resolve-InstallPayload {
    $payload = Resolve-Payload
    Assert-FileExists $payload.Asi 'build with cmake\build.bat, or use the release zip'
    Assert-FileExists $payload.LocationsCsv 'the release payload is incomplete'
    Assert-FileExists $payload.CatalogueCsv 'the release payload is incomplete'
    Assert-FileExists $payload.ThemeIni 'run branding\make-branding.ps1, or use the release zip'
    if (-not (Test-Path -LiteralPath $payload.ThemeDir -PathType Container)) {
        throw "missing theme images folder: $($payload.ThemeDir)"
    }
    return $payload
}

function Find-HostAsi([string]$ModsPath) {
    $candidates = @(Get-ChildItem -LiteralPath $ModsPath -Filter '*.asi' -File -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -ne 'GTAVI-Restoration.asi' })
    if ($candidates.Count -eq 0) {
        throw "not a mods folder (no menu host .asi): $ModsPath"
    }
    $matches = @()
    foreach ($candidate in $candidates) {
        $base = [System.IO.Path]::GetFileNameWithoutExtension($candidate.Name)
        if (Test-Path -LiteralPath (Join-Path $ModsPath $base) -PathType Container) {
            $matches += $candidate
        }
    }
    if ($matches.Count -eq 0) {
        throw "menu host folder not found next to $($candidates[0].Name)"
    }
    if ($matches.Count -gt 1) {
        throw "more than one menu host found in ${ModsPath}; remove the extra one first"
    }
    return $matches[0]
}

function Resolve-Mods([string]$ModsPath, [bool]$NeedTheme) {
    if ([string]::IsNullOrWhiteSpace($ModsPath)) {
        throw 'pass your mods folder: -Mods <path> (or drag the folder onto Install.cmd)'
    }
    if (-not (Test-Path -LiteralPath $ModsPath -PathType Container)) {
        throw "mods folder not found: $ModsPath"
    }
    $mods = (Resolve-Path -LiteralPath $ModsPath).Path
    $hook = Join-Path $mods 'ViceHook.dll'
    if (-not (Test-Path -LiteralPath $hook -PathType Leaf)) {
        throw "not a mods folder (no ViceHook.dll): $mods"
    }
    $hostAsi = Find-HostAsi $mods
    $hostName = [System.IO.Path]::GetFileNameWithoutExtension($hostAsi.Name)
    $hostDir = Join-Path $mods $hostName
    $themes = Join-Path $hostDir 'themes'
    $settings = Join-Path $hostDir 'settings.ini'
    if ($NeedTheme) {
        if (-not (Test-Path -LiteralPath $themes -PathType Container)) {
            throw "menu host layout incomplete (no themes folder under $hostDir)"
        }
        if (-not (Test-Path -LiteralPath $settings -PathType Leaf)) {
            throw "no settings.ini under $hostDir; launch your menu host once first"
        }
    }
    return @{
        Mods     = $mods
        HostAsi  = $hostAsi.FullName
        HostName = $hostName
        HostDir  = $hostDir
        Themes   = $themes
        Settings = $settings
    }
}

function Assert-NotLocked([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path)) { return }
    try {
        $stream = [System.IO.File]::Open($Path, 'Open', 'ReadWrite', 'None')
        $stream.Dispose()
    } catch {
        throw "close the game first: $Path is in use"
    }
}

function Assert-SameHash([string]$Source, [string]$Destination) {
    if (-not (Test-Path -LiteralPath $Destination -PathType Leaf)) {
        throw "copy missing after install: $Destination"
    }
    $sourceHash = Get-Sha256 $Source
    $copyHash = Get-Sha256 $Destination
    if ($sourceHash -ne $copyHash) {
        throw "copy mismatch after install: $Destination"
    }
}

function Install-Theme($Target, $Payload) {
    $assets = @(Get-ChildItem -LiteralPath $Payload.ThemeDir -Filter '*.png' -File)
    if ($assets.Count -lt 6) {
        throw "expected 6 PNGs in $($Payload.ThemeDir), found $($assets.Count)"
    }

    $destIni = Join-Path $Target.Themes 'vice_neon.ini'
    $destAssets = Join-Path $Target.Themes 'vice_neon'
    $legacyBanner = Join-Path $Target.Themes 'vice_neon_banner.png'
    $stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
    $backup = Join-Path $Target.Themes "branding-backup-$stamp"
    if ((Test-Path -LiteralPath $destIni) -or (Test-Path -LiteralPath $destAssets) -or
        (Test-Path -LiteralPath $legacyBanner)) {
        New-Item -ItemType Directory -Force $backup | Out-Null
        if (Test-Path -LiteralPath $destIni) { Copy-Item -LiteralPath $destIni -Destination $backup }
        if (Test-Path -LiteralPath $destAssets) {
            Copy-Item -LiteralPath $destAssets -Destination $backup -Recurse
        }
        if (Test-Path -LiteralPath $legacyBanner) {
            Copy-Item -LiteralPath $legacyBanner -Destination $backup
            Remove-Item -LiteralPath $legacyBanner
        }
        Write-Host "previous branding backed up: $backup"
    }

    Copy-Item -LiteralPath $Payload.ThemeIni -Destination $destIni -Force
    New-Item -ItemType Directory -Force $destAssets | Out-Null
    foreach ($asset in $assets) {
        Copy-Item -LiteralPath $asset.FullName -Destination (Join-Path $destAssets $asset.Name) -Force
    }
    Assert-SameHash $Payload.ThemeIni $destIni
    foreach ($asset in $assets) {
        Assert-SameHash $asset.FullName (Join-Path $destAssets $asset.Name)
    }
    Write-Host "installed theme: $destIni (+ $($assets.Count) PNGs, all hash-verified)"

    Copy-Item -LiteralPath $Target.Settings -Destination "$($Target.Settings).bak" -Force
    $lines = [System.IO.File]::ReadAllLines($Target.Settings)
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
    # The host forces its holiday accent when this key is absent, after reading
    # theme_file, so a fresh install otherwise falls back to its stock look.
    if (-not $holiday) { $lines = $lines + 'holiday_2026=1' }
    [System.IO.File]::WriteAllLines($Target.Settings, $lines)
    Write-Host "settings.ini: theme_file = vice_neon.ini, holiday_2026=1 (backup: $($Target.Settings).bak)"
}

function Install-Addon([string]$ModsPath, [bool]$InstallTheme, $Payload) {
    $target = Resolve-Mods $ModsPath -NeedTheme $InstallTheme

    Assert-NotLocked $target.HostAsi
    Assert-NotLocked (Join-Path $target.Mods 'ViceHook.dll')
    $destAsi = Join-Path $target.Mods 'GTAVI-Restoration.asi'
    if (Test-Path -LiteralPath $destAsi) { Assert-NotLocked $destAsi }
    if ($InstallTheme) { Assert-NotLocked $target.Settings }

    $addonDir = Join-Path $target.HostDir "addons\$AddonId"
    $destLocations = Join-Path $addonDir 'locations.csv'
    $destCatalogue = Join-Path $addonDir 'catalogue.csv'

    # Back up the existing payload before the first write. A failed backup
    # aborts with the destination untouched; a failed copy restores the
    # previous files and hash-verifies them.
    $stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
    $backupDir = Join-Path $target.Mods ".restoration-backup\install-$stamp"
    New-Item -ItemType Directory -Force $backupDir | Out-Null
    if (-not (Test-Path -LiteralPath $backupDir -PathType Container)) {
        throw "could not create the install backup folder: $backupDir"
    }
    $backups = @()
    foreach ($item in @(
        @{ Dest = $destAsi; Name = 'GTAVI-Restoration.asi' },
        @{ Dest = $destLocations; Name = 'locations.csv' },
        @{ Dest = $destCatalogue; Name = 'catalogue.csv' })) {
        if (Test-Path -LiteralPath $item.Dest -PathType Leaf) {
            $bak = Join-Path $backupDir $item.Name
            Copy-Item -LiteralPath $item.Dest -Destination $bak -Force
            if ((Get-Sha256 $item.Dest) -ne (Get-Sha256 $bak)) {
                throw "backup verification failed for $($item.Dest); nothing was changed"
            }
            $backups += @{ Dest = $item.Dest; Bak = $bak; Existed = $true }
        } else {
            $backups += @{ Dest = $item.Dest; Bak = $null; Existed = $false }
        }
    }

    try {
        if (-not (Test-Path -LiteralPath $addonDir)) {
            New-Item -ItemType Directory -Force $addonDir | Out-Null
        }
        if (-not (Test-Path -LiteralPath $addonDir -PathType Container)) {
            throw "could not create the addon data folder: $addonDir"
        }

        # CSVs first, the ASI last: a half-installed addon with stale data is
        # worse than one that never loaded.
        Copy-Item -LiteralPath $Payload.LocationsCsv -Destination $destLocations -Force
        Copy-Item -LiteralPath $Payload.CatalogueCsv -Destination $destCatalogue -Force
        Copy-Item -LiteralPath $Payload.Asi -Destination $destAsi -Force
        Assert-SameHash $Payload.LocationsCsv $destLocations
        Assert-SameHash $Payload.CatalogueCsv $destCatalogue
        Assert-SameHash $Payload.Asi $destAsi
    } catch {
        $restoreErrors = @()
        foreach ($entry in $backups) {
            try {
                if ($entry.Existed) {
                    Copy-Item -LiteralPath $entry.Bak -Destination $entry.Dest -Force
                    if ((Get-Sha256 $entry.Bak) -ne (Get-Sha256 $entry.Dest)) {
                        $restoreErrors += $entry.Dest
                    }
                } elseif (Test-Path -LiteralPath $entry.Dest) {
                    Remove-Item -LiteralPath $entry.Dest -Force
                }
            } catch {
                $restoreErrors += $entry.Dest
            }
        }
        if ($restoreErrors.Count -gt 0) {
            throw "install failed ($($_.Exception.Message)) and rollback failed for: $($restoreErrors -join ', ')"
        }
        throw "install failed and the previous payload was restored: $($_.Exception.Message)"
    }
    Write-Host "installed addon: $destAsi"
    Write-Host "installed data:  $destLocations, $destCatalogue (hash-verified)"

    if ($InstallTheme) { Install-Theme $target $Payload }

    Write-Host ''
    Write-Host 'Start the game, load in, press F4 and open Addons > Vice Restoration.'
    if ($InstallTheme) {
        Write-Host 'If the menu header still looks stock, pick it once:'
        Write-Host '  F4 > Menu Settings > Accent Color > Vice Neon (Reload Themes if unlisted)'
        Write-Host "Rollback: delete themes\vice_neon.ini and themes\vice_neon\, then restore $($Target.Settings).bak"
    }
}

function Assert-Throws($Action, [string]$Needle) {
    $threw = $false
    try {
        & $Action
    } catch {
        $threw = $true
        if ($_.Exception.Message -notmatch $Needle) {
            throw "unexpected refusal: $($_.Exception.Message)"
        }
    }
    if (-not $threw) { throw "expected a refusal containing '$Needle'" }
}

function New-FakeTree([string]$Root, [bool]$WithHostAsi, [bool]$WithHook) {
    $mods = Join-Path $Root 'mods'
    $hostDir = Join-Path $mods 'SampleHost'
    New-Item -ItemType Directory -Force (Join-Path $hostDir 'themes') | Out-Null
    New-Item -ItemType Directory -Force (Join-Path $hostDir 'addons') | Out-Null
    if ($WithHostAsi) { [System.IO.File]::WriteAllText((Join-Path $mods 'SampleHost.asi'), 'host') }
    if ($WithHook) { [System.IO.File]::WriteAllText((Join-Path $mods 'ViceHook.dll'), 'hook') }
    [System.IO.File]::WriteAllText((Join-Path $hostDir 'settings.ini'),
        "theme_file = stock.ini`nholiday_2026=0`nvolume = 7`n")
    return $mods
}

function Run-SelfTest {
    $payload = Resolve-InstallPayload
    $root = Join-Path $PSScriptRoot 'build\install-selftest'
    if (Test-Path -LiteralPath $root) { Remove-Item -LiteralPath $root -Recurse -Force }

    # 1. Full install: copy, hashes, theme files and settings.ini rewrite.
    $mods = New-FakeTree (Join-Path $root 'case1') $true $true
    Install-Addon $mods $true $payload
    $destAsi = Join-Path $mods 'GTAVI-Restoration.asi'
    if ((Get-Sha256 $payload.Asi) -ne (Get-Sha256 $destAsi)) { throw 'selftest: ASI hash mismatch' }
    $addonDir = Join-Path $mods "SampleHost\addons\$AddonId"
    if ((Get-Sha256 $payload.LocationsCsv) -ne (Get-Sha256 (Join-Path $addonDir 'locations.csv'))) {
        throw 'selftest: locations.csv hash mismatch'
    }
    if ((Get-Sha256 $payload.CatalogueCsv) -ne (Get-Sha256 (Join-Path $addonDir 'catalogue.csv'))) {
        throw 'selftest: catalogue.csv hash mismatch'
    }
    $themeIni = Join-Path $mods 'SampleHost\themes\vice_neon.ini'
    if ((Get-Sha256 $payload.ThemeIni) -ne (Get-Sha256 $themeIni)) {
        throw 'selftest: theme ini hash mismatch'
    }
    $themeAssets = @(Get-ChildItem -LiteralPath (Join-Path $mods 'SampleHost\themes\vice_neon') -Filter '*.png' -File)
    if ($themeAssets.Count -lt 6) { throw 'selftest: theme PNGs not installed' }
    $settings = Join-Path $mods 'SampleHost\settings.ini'
    $settingsText = [System.IO.File]::ReadAllText($settings)
    if ($settingsText -notmatch 'theme_file = vice_neon\.ini') {
        throw 'selftest: settings.ini missing theme_file'
    }
    if ($settingsText -notmatch 'holiday_2026=1') {
        throw 'selftest: settings.ini missing holiday_2026=1'
    }
    if (-not (Test-Path -LiteralPath "$settings.bak")) {
        throw 'selftest: settings.ini backup missing'
    }

    # 2. Missing host .asi is refused before anything is copied.
    $mods = New-FakeTree (Join-Path $root 'case2') $false $true
    Assert-Throws { Install-Addon $mods $true $payload } 'no menu host'
    if (Test-Path -LiteralPath (Join-Path $mods 'GTAVI-Restoration.asi')) {
        throw 'selftest: refused install copied the ASI'
    }

    # 3. Missing ViceHook.dll is refused before anything is copied.
    $mods = New-FakeTree (Join-Path $root 'case3') $true $false
    Assert-Throws { Install-Addon $mods $true $payload } 'no ViceHook.dll'
    if (Test-Path -LiteralPath (Join-Path $mods 'GTAVI-Restoration.asi')) {
        throw 'selftest: refused install copied the ASI'
    }

    # 4. A locked host .asi means the game is running: refuse before copying.
    $mods = New-FakeTree (Join-Path $root 'case4') $true $true
    $hostAsi = Join-Path $mods 'SampleHost.asi'
    $lock = [System.IO.File]::Open($hostAsi, 'Open', 'ReadWrite', 'None')
    try {
        Assert-Throws { Install-Addon $mods $true $payload } 'close the game'
    } finally {
        $lock.Dispose()
    }
    if (Test-Path -LiteralPath (Join-Path $mods 'GTAVI-Restoration.asi')) {
        throw 'selftest: locked install copied the ASI'
    }

    # 5. -SkipTheme leaves the host's theme and settings.ini untouched.
    $mods = New-FakeTree (Join-Path $root 'case5') $true $true
    $settings = Join-Path $mods 'SampleHost\settings.ini'
    $before = [System.IO.File]::ReadAllText($settings)
    Install-Addon $mods $false $payload
    if ([System.IO.File]::ReadAllText($settings) -ne $before) {
        throw 'selftest: SkipTheme modified settings.ini'
    }
    if (Test-Path -LiteralPath (Join-Path $mods 'SampleHost\themes\vice_neon.ini')) {
        throw 'selftest: SkipTheme installed the theme'
    }
    if (-not (Test-Path -LiteralPath (Join-Path $mods 'GTAVI-Restoration.asi'))) {
        throw 'selftest: SkipTheme did not install the ASI'
    }

    # 6. A failure after the CSVs were copied restores the previous payload.
    $mods = New-FakeTree (Join-Path $root 'case6') $true $true
    $addonDir = Join-Path $mods "SampleHost\addons\$AddonId"
    New-Item -ItemType Directory -Force $addonDir | Out-Null
    [System.IO.File]::WriteAllText((Join-Path $addonDir 'locations.csv'), 'OLD-LOC')
    [System.IO.File]::WriteAllText((Join-Path $addonDir 'catalogue.csv'), 'OLD-CAT')
    $broken = @{
        Asi          = Join-Path $root 'missing.asi'
        LocationsCsv = $payload.LocationsCsv
        CatalogueCsv = $payload.CatalogueCsv
        ThemeIni     = $payload.ThemeIni
        ThemeDir     = $payload.ThemeDir
    }
    Assert-Throws { Install-Addon $mods $false $broken } 'previous payload was restored'
    if ([System.IO.File]::ReadAllText((Join-Path $addonDir 'locations.csv')) -ne 'OLD-LOC') {
        throw 'selftest: rollback did not restore locations.csv'
    }
    if ([System.IO.File]::ReadAllText((Join-Path $addonDir 'catalogue.csv')) -ne 'OLD-CAT') {
        throw 'selftest: rollback did not restore catalogue.csv'
    }
    if (Test-Path -LiteralPath (Join-Path $mods 'GTAVI-Restoration.asi')) {
        throw 'selftest: failed install left a new ASI behind'
    }

    # 7. -SkipTheme accepts a host folder without a themes directory.
    $mods = New-FakeTree (Join-Path $root 'case7') $true $true
    Remove-Item -LiteralPath (Join-Path $mods 'SampleHost\themes') -Recurse -Force
    Install-Addon $mods $false $payload
    if (-not (Test-Path -LiteralPath (Join-Path $mods 'GTAVI-Restoration.asi'))) {
        throw 'selftest: SkipTheme without a themes folder did not install the ASI'
    }

    Write-Host '[PASS] install self-test: copy + hashes, missing host file refusal, locked refusal, theme settings write, SkipTheme, rollback, SkipTheme without themes'
}

if ($SelfTest) {
    try {
        Run-SelfTest
    } catch {
        Write-Host "[FAIL] $($_.Exception.Message)"
        exit 1
    }
    exit 0
}

try {
    $payload = Resolve-InstallPayload
    Install-Addon $Mods (-not $SkipTheme) $payload
} catch {
    Write-Host "[FAIL] $($_.Exception.Message)"
    exit 1
}
exit 0
