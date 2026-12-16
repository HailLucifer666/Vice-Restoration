# Draws the promotion assets beside the Vice Neon pack: the README badges and
# the PortWatch submission banner (1280x720) + icon (256x256).
#
#   powershell -ExecutionPolicy Bypass -File make-promo.ps1
param(
    [string]$MediaDir = (Join-Path $PSScriptRoot '..\..\docs\media')
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$badges = Join-Path $MediaDir 'badges'
$promo = Join-Path $MediaDir 'portwatch'
foreach ($d in @($badges, $promo)) {
    if (-not (Test-Path -LiteralPath $d)) { New-Item -ItemType Directory -Force $d | Out-Null }
}

$pink = [System.Drawing.Color]::FromArgb(255, 62, 165)
$cyan = [System.Drawing.Color]::FromArgb(46, 230, 255)
$white = [System.Drawing.Color]::FromArgb(245, 242, 255)
$dim = [System.Drawing.Color]::FromArgb(220, 172, 166, 204)
$night = [System.Drawing.Color]::FromArgb(26, 11, 46)

# ---- README badges, same shape as the existing badge SVGs ------------------
function Write-Badge([string]$name, [string]$label, [string]$value, [string]$color, [int]$width, [int]$divider) {
    $lw = $divider; $vw = $width - $divider
    $svg = @"
<svg xmlns="http://www.w3.org/2000/svg" width="$width" height="28" viewBox="0 0 $width 28" role="img" aria-label="${label}: $value">
  <rect x="0.5" y="0.5" width="$($width - 1)" height="27" rx="6" fill="#120A1E" stroke="#2A1B40"/>
  <line x1="$divider" y1="4" x2="$divider" y2="24" stroke="#2A1B40"/>
  <text x="$([int]($lw / 2))" y="18" text-anchor="middle" font-family="Segoe UI, Arial, Helvetica, sans-serif" font-size="11" fill="#B9AECB">$label</text>
  <text x="$($divider + [int]($vw / 2))" y="18" text-anchor="middle" font-family="Segoe UI, Arial, Helvetica, sans-serif" font-size="11" font-weight="700" fill="$color">$value</text>
</svg>
"@
    [System.IO.File]::WriteAllText((Join-Path $badges $name), $svg.Replace("`r`n", "`n"), [System.Text.UTF8Encoding]::new($false))
    Write-Host "wrote $name"
}
Write-Badge 'vi-release.svg' 'release'    'v1.0.0'       '#FF3FA4' 240 85
Write-Badge 'vi-game.svg'   'game'        'GTA VI 1.0.2.1' '#2DD4BF' 280 110
Write-Badge 'vi-host.svg'   'tested on'   'Larp + Vodka'   '#2DD4BF' 300 130
Write-Badge 'vi-tests.svg'  'addon tests' '198/198'        '#FF3FA4' 280 120
Write-Badge 'vi-probes.svg' 'probes'      '89/89 caught'   '#2DD4BF' 280 110

# ---- helpers ---------------------------------------------------------------
function Draw-Palm($g, [double]$x, [double]$baseY, [double]$height, $color) {
    $pen = New-Object System.Drawing.Pen($color, [Math]::Max(2.0, $height * 0.03))
    $pen.StartCap = 'Round'; $pen.EndCap = 'Round'
    $path = New-Object System.Drawing.Drawing2D.GraphicsPath
    $path.AddBezier([single]$x, [single]$baseY,
        [single]($x + $height * 0.04), [single]($baseY - $height * 0.25),
        [single]($x + $height * 0.10), [single]($baseY - $height * 0.45),
        [single]($x + $height * 0.13), [single]($baseY - $height * 0.64))
    $g.DrawPath($pen, $path); $path.Dispose()
    $topX = $x + $height * 0.13; $topY = $baseY - $height * 0.64
    $tips = @(@(-0.62, 0.10), @(-0.44, -0.16), @(-0.14, -0.30), @(0.18, -0.28), @(0.46, -0.14), @(0.62, 0.08))
    foreach ($t in $tips) {
        $fx = $topX + $t[0] * $height * 0.95; $fy = $topY + $t[1] * $height * 0.95
        $frond = New-Object System.Drawing.Drawing2D.GraphicsPath
        $frond.AddBezier([single]$topX, [single]$topY,
            [single]($topX + ($fx - $topX) * 0.45), [single]($topY + ($fy - $topY) * 0.05 - $height * 0.10),
            [single]($topX + ($fx - $topX) * 0.80), [single]($fy - $height * 0.04),
            [single]$fx, [single]$fy)
        $g.DrawPath($pen, $frond); $frond.Dispose()
    }
    $pen.Dispose()
}

# ---- PortWatch banner 1280x720 ---------------------------------------------
$W = 1280; $H = 720
$bmp = New-Object System.Drawing.Bitmap($W, $H)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.SmoothingMode = 'AntiAlias'; $g.TextRenderingHint = 'AntiAliasGridFit'
$rect = New-Object System.Drawing.Rectangle(0, 0, $W, $H)
$sky = New-Object System.Drawing.Drawing2D.LinearGradientBrush($rect, [System.Drawing.Color]::FromArgb(255, 26, 11, 46), [System.Drawing.Color]::FromArgb(255, 5, 3, 10), 90.0)
$g.FillRectangle($sky, $rect); $sky.Dispose()

$horizonY = [int]($H * 0.72)
$sunX = [int]($W * 0.78); $sunR = [int]($H * 0.24)
$glowPath = New-Object System.Drawing.Drawing2D.GraphicsPath
$glowPath.AddEllipse(($sunX - $sunR * 2.6), ($horizonY - $sunR * 1.9), ($sunR * 5.2), ($sunR * 3.8))
$glowBrush = New-Object System.Drawing.Drawing2D.PathGradientBrush($glowPath)
$glowBrush.CenterColor = [System.Drawing.Color]::FromArgb(70, 255, 62, 165)
$glowBrush.SurroundColors = @([System.Drawing.Color]::FromArgb(0, 255, 62, 165))
$g.FillPath($glowBrush, $glowPath); $glowBrush.Dispose(); $glowPath.Dispose()

$sunRect = New-Object System.Drawing.Rectangle(($sunX - $sunR), ($horizonY - $sunR), ($sunR * 2), ($sunR * 2))
$sunBrush = New-Object System.Drawing.Drawing2D.LinearGradientBrush($sunRect, [System.Drawing.Color]::FromArgb(235, 255, 62, 165), [System.Drawing.Color]::FromArgb(225, 255, 138, 92), 90.0)
$g.FillEllipse($sunBrush, $sunRect); $sunBrush.Dispose()

$gridCyan = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(70, 46, 230, 255), 2)
$gridPink = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(46, 255, 62, 165), 2)
for ($i = -14; $i -le 14; $i++) {
    $pen = if (($i % 2) -eq 0) { $gridCyan } else { $gridPink }
    $g.DrawLine($pen, $sunX, $horizonY, $sunX + $i * 180, $H)
}
for ($t = 0.06; $t -lt 1.0; $t += 0.09) {
    $y = $horizonY + [int](($H - $horizonY) * ($t * $t))
    $pen = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb([int](90 * (1.0 - $t)), 46, 230, 255), 2)
    $g.DrawLine($pen, 0, $y, $W, $y); $pen.Dispose()
}
$gridCyan.Dispose(); $gridPink.Dispose()

$silhouette = [System.Drawing.Color]::FromArgb(255, 5, 3, 10)
Draw-Palm $g ($W * 0.07) $horizonY 240 $silhouette
Draw-Palm $g ($W * 0.93) $horizonY 180 $silhouette

$logo = [System.Drawing.Image]::FromFile((Join-Path $PSScriptRoot 'vice_neon\logo.png'))
$aspect = $logo.Width / $logo.Height
$lw = $W * 0.70; $lh = $lw / $aspect
$g.DrawImage($logo, [single](($W - $lw) / 2.0), [single](($horizonY * 0.50) - $lh / 2.0), [single]$lw, [single]$lh)
$logo.Dispose()

$fontSmall = New-Object System.Drawing.Font('Segoe UI', 22, [System.Drawing.FontStyle]::Regular, [System.Drawing.GraphicsUnit]::Pixel)
$smallFmt = New-Object System.Drawing.StringFormat
$smallFmt.Alignment = 'Center'; $smallFmt.LineAlignment = 'Center'
$smallBrush = New-Object System.Drawing.SolidBrush($dim)
$g.DrawString('F4 ADDON  /  GTA VI 1.0.2.1  /  LARP + VODKA', $fontSmall, $smallBrush, [single]($W / 2.0), [single]($H - 56), $smallFmt)
$smallBrush.Dispose(); $smallFmt.Dispose(); $fontSmall.Dispose(); $g.Dispose()
$bmp.Save((Join-Path $promo 'banner.png'), [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
Write-Host 'wrote portwatch\banner.png'

# ---- PortWatch icon 256x256 ------------------------------------------------
$s = 256
$icon = New-Object System.Drawing.Bitmap($s, $s)
$ig = [System.Drawing.Graphics]::FromImage($icon)
$ig.SmoothingMode = 'AntiAlias'; $ig.TextRenderingHint = 'AntiAliasGridFit'
$irect = New-Object System.Drawing.Rectangle(0, 0, $s, $s)
$ibg = New-Object System.Drawing.Drawing2D.LinearGradientBrush($irect, [System.Drawing.Color]::FromArgb(255, 26, 11, 46), [System.Drawing.Color]::FromArgb(255, 5, 3, 10), 90.0)
$ig.FillRectangle($ibg, $irect); $ibg.Dispose()
$isun = New-Object System.Drawing.Rectangle(146, 34, 86, 86)
$isunBrush = New-Object System.Drawing.Drawing2D.LinearGradientBrush($isun, [System.Drawing.Color]::FromArgb(235, 255, 62, 165), [System.Drawing.Color]::FromArgb(225, 255, 138, 92), 90.0)
$ig.FillEllipse($isunBrush, $isun); $isunBrush.Dispose()
$igrid = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(60, 46, 230, 255), 2)
for ($i = 0; $i -lt 5; $i++) { $ig.DrawLine($igrid, 0, 172 + $i * 18, $s, 172 + $i * 18) }
$igrid.Dispose()
$monoFont = New-Object System.Drawing.Font('Segoe UI', 104, [System.Drawing.FontStyle]::Bold, [System.Drawing.GraphicsUnit]::Pixel)
$monoFmt = New-Object System.Drawing.StringFormat
$monoFmt.Alignment = 'Center'; $monoFmt.LineAlignment = 'Center'
$mPink = New-Object System.Drawing.SolidBrush($pink)
$mCyan = New-Object System.Drawing.SolidBrush($cyan)
$mWhite = New-Object System.Drawing.SolidBrush($white)
$cx = 128; $cy = 122
$ig.DrawString('VR', $monoFont, $mPink, [single]($cx - 4), [single]($cy + 3), $monoFmt)
$ig.DrawString('VR', $monoFont, $mCyan, [single]($cx + 4), [single]($cy - 3), $monoFmt)
$ig.DrawString('VR', $monoFont, $mWhite, [single]$cx, [single]$cy, $monoFmt)
$mPink.Dispose(); $mCyan.Dispose(); $mWhite.Dispose(); $monoFmt.Dispose(); $monoFont.Dispose(); $ig.Dispose()
$icon.Save((Join-Path $promo 'icon.png'), [System.Drawing.Imaging.ImageFormat]::Png); $icon.Dispose()
Write-Host 'wrote portwatch\icon.png'
