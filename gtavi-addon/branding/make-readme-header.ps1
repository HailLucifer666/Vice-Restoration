# Draws the README header strip from the Vice Neon pack exactly as Kerosene
# composites it in game: banner scene stretched across the menu header, three
# banner hairlines, and the wordmark lockup centred at 70% of the header.
#
#   powershell -ExecutionPolicy Bypass -File make-readme-header.ps1
param(
    [int]$Width = 1600,
    [string]$Out = (Join-Path $PSScriptRoot '..\..\docs\media\vice-restoration-header.png')
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$pack = Join-Path $PSScriptRoot 'vice_neon'
$bannerPath = Join-Path $pack 'banner.png'
$logoPath = Join-Path $pack 'logo.png'
foreach ($p in @($bannerPath, $logoPath)) {
    if (-not (Test-Path -LiteralPath $p)) { throw "missing $p (run make-branding.ps1)" }
}

# Kerosene's menu header box: menu_width 0.25 of the window by banner_height
# 0.088 of the window at 16:9 -> 5.2:1. Keep the README strip at the same ratio.
$H = [int][Math]::Round($Width * 492.0 / 2560.0)
$bmp = New-Object System.Drawing.Bitmap($Width, $H)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.InterpolationMode = 'HighQualityBicubic'
$g.SmoothingMode = 'AntiAlias'

$banner = [System.Drawing.Image]::FromFile($bannerPath)
$g.DrawImage($banner, 0, 0, $Width, $H)
$banner.Dispose()

# banner_lines: three 1px cyan lines near the bottom, fading (0x34, 0x24, 0x14).
$scale = $H / 91.6
for ($i = 0; $i -lt 3; $i++) {
    $y = [single]($H - (7 + $i * 6) * $scale)
    $a = 0x34 - $i * 0x10
    $pen = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb($a, 46, 230, 255), [Math]::Max(1, [int][Math]::Round($scale)))
    $g.DrawLine($pen, 0, [int]$y, $Width, [int]$y)
    $pen.Dispose()
}

# logo_image: centred, 70% of the header height, capped at 80% of the width.
$logo = [System.Drawing.Image]::FromFile($logoPath)
$aspect = $logo.Width / $logo.Height
$lh = $H * 0.70
$lw = $lh * $aspect
if ($lw -gt $Width * 0.80) { $lw = $Width * 0.80; $lh = $lw / $aspect }
$lx = ($Width - $lw) / 2.0
$ly = ($H - $lh) * 0.45
$g.DrawImage($logo, [single]$lx, [single]$ly, [single]$lw, [single]$lh)
$logo.Dispose()
$g.Dispose()

$dir = Split-Path -Parent $Out
if (-not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Force $dir | Out-Null }
$bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()
Write-Host ("wrote {0} ({1}x{2})" -f $Out, $Width, $H)
