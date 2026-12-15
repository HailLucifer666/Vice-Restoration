# Draws the complete Vice Neon theme pack: banner, logo monogram, menu
# background, selection bar, description and footer strips.
#
# The PNGs are committed, so a normal install never needs this script. Run it
# after a name or palette change, then commit both the script and its output.
#
#   powershell -ExecutionPolicy Bypass -File make-branding.ps1
#
# Miami sunset, drawn from scratch: deep navy sky, pink-to-cyan horizon, a
# perspective grid and palm silhouettes. No Kerosene flame, no stock art.
param(
    [string]$OutDir = (Join-Path $PSScriptRoot 'vice_neon'),
    [string]$Title = 'VICE RESTORATION',
    [string]$Subtitle = 'CLASSIC SANDBOX  /  LEONIDA'
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

if (-not (Test-Path -LiteralPath $OutDir)) {
    New-Item -ItemType Directory -Force $OutDir | Out-Null
}

$pink = [System.Drawing.Color]::FromArgb(255, 62, 165)
$cyan = [System.Drawing.Color]::FromArgb(46, 230, 255)
$white = [System.Drawing.Color]::FromArgb(245, 242, 255)
$dim = [System.Drawing.Color]::FromArgb(220, 172, 166, 204)
$night = [System.Drawing.Color]::FromArgb(26, 11, 46)

function New-Canvas([int]$w, [int]$h) {
    $bmp = New-Object System.Drawing.Bitmap($w, $h)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'
    $g.TextRenderingHint = 'AntiAliasGridFit'
    return @($bmp, $g)
}

function Save-Canvas($bmp, $g, [string]$path) {
    $dir = Split-Path -Parent $path
    if (-not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Force $dir | Out-Null }
    $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose(); $bmp.Dispose()
    Write-Host "wrote $path"
}

function Draw-Palm($g, [double]$x, [double]$baseY, [double]$height, $color) {
    $pen = New-Object System.Drawing.Pen($color, [Math]::Max(2.0, $height * 0.03))
    $pen.StartCap = 'Round'; $pen.EndCap = 'Round'
    # Trunk: a single curve leaning right the way a wind-bent palm does.
    $path = New-Object System.Drawing.Drawing2D.GraphicsPath
    $path.AddBezier(
        [single]$x, [single]$baseY,
        [single]($x + $height * 0.04), [single]($baseY - $height * 0.25),
        [single]($x + $height * 0.10), [single]($baseY - $height * 0.45),
        [single]($x + $height * 0.13), [single]($baseY - $height * 0.64))
    $g.DrawPath($pen, $path)
    $path.Dispose()

    $topX = $x + $height * 0.13
    $topY = $baseY - $height * 0.64
    # Fronds fall away and droop; a straight spoke reads as a spider.
    $tips = @(
        @(-0.62, 0.10), @(-0.44, -0.16), @(-0.14, -0.30),
        @(0.18, -0.28), @(0.46, -0.14), @(0.62, 0.08)
    )
    foreach ($t in $tips) {
        $fx = $topX + $t[0] * $height * 0.95
        $fy = $topY + $t[1] * $height * 0.95
        $frond = New-Object System.Drawing.Drawing2D.GraphicsPath
        $frond.AddBezier(
            [single]$topX, [single]$topY,
            [single]($topX + ($fx - $topX) * 0.45), [single]($topY + ($fy - $topY) * 0.05 - $height * 0.10),
            [single]($topX + ($fx - $topX) * 0.80), [single]($fy - $height * 0.04),
            [single]$fx, [single]$fy)
        $g.DrawPath($pen, $frond)
        $frond.Dispose()
    }
    $pen.Dispose()
}

# ---- banner ---------------------------------------------------------------
$w = 2560; $h = 674
$banner, $bg = New-Canvas $w $h
$rect = New-Object System.Drawing.Rectangle(0, 0, $w, $h)
$sky = New-Object System.Drawing.Drawing2D.LinearGradientBrush(
    $rect,
    [System.Drawing.Color]::FromArgb(255, 26, 11, 46),
    [System.Drawing.Color]::FromArgb(255, 5, 3, 10),
    90.0)
$bg.FillRectangle($sky, $rect)
$sky.Dispose()

$horizonY = [int]($h * 0.74)
$sunX = [int]($w * 0.80)
$sunR = [int]($h * 0.26)

# Horizon glow behind the sun: one radial gradient, because stacked ellipses
# leave visible rings across the sky.
$glowPath = New-Object System.Drawing.Drawing2D.GraphicsPath
$glowPath.AddEllipse(($sunX - $sunR * 2.6), ($horizonY - $sunR * 1.9), ($sunR * 5.2), ($sunR * 3.8))
$glowBrush = New-Object System.Drawing.Drawing2D.PathGradientBrush($glowPath)
$glowBrush.CenterColor = [System.Drawing.Color]::FromArgb(70, 255, 62, 165)
$glowBrush.SurroundColors = @([System.Drawing.Color]::FromArgb(0, 255, 62, 165))
$bg.FillPath($glowBrush, $glowPath)
$glowBrush.Dispose(); $glowPath.Dispose()

# Sun: half above the horizon, pink over orange.
$sunRect = New-Object System.Drawing.Rectangle(($sunX - $sunR), ($horizonY - $sunR), ($sunR * 2), ($sunR * 2))
$sunBrush = New-Object System.Drawing.Drawing2D.LinearGradientBrush(
    $sunRect,
    [System.Drawing.Color]::FromArgb(235, 255, 62, 165),
    [System.Drawing.Color]::FromArgb(225, 255, 138, 92),
    90.0)
$bg.FillEllipse($sunBrush, $sunRect)
$sunBrush.Dispose()

# Perspective grid: lines to the vanishing point, then rows that crowd together.
$gridCyan = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(70, 46, 230, 255), 2)
$gridPink = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(46, 255, 62, 165), 2)
for ($i = -14; $i -le 14; $i++) {
    $pen = if (($i % 2) -eq 0) { $gridCyan } else { $gridPink }
    $bg.DrawLine($pen, $sunX, $horizonY, $sunX + $i * 260, $h)
}
for ($t = 0.06; $t -lt 1.0; $t += 0.09) {
    $y = $horizonY + [int](($h - $horizonY) * ($t * $t))
    $alpha = [int](90 * (1.0 - $t))
    $pen = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb($alpha, 46, 230, 255), 2)
    $bg.DrawLine($pen, 0, $y, $w, $y)
    $pen.Dispose()
}
$gridCyan.Dispose(); $gridPink.Dispose()

# Palms: silhouette only, away from the wordmark side.
$silhouette = [System.Drawing.Color]::FromArgb(255, 5, 3, 10)
Draw-Palm $bg ($w * 0.68) $horizonY 250 $silhouette
Draw-Palm $bg ($w * 0.95) $horizonY 190 $silhouette

# Wordmark. The left ~22% is left clear for the host's logo slot
# (logo_image), so the two marks never land on top of each other.
$family = 'Segoe UI'
$fontTitle = New-Object System.Drawing.Font($family, 92, [System.Drawing.FontStyle]::Bold, [System.Drawing.GraphicsUnit]::Pixel)
$fontSub = New-Object System.Drawing.Font($family, 28, [System.Drawing.FontStyle]::Regular, [System.Drawing.GraphicsUnit]::Pixel)
$fmt = New-Object System.Drawing.StringFormat
$fmt.Alignment = 'Near'; $fmt.LineAlignment = 'Center'
$shadowPink = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(210, 255, 62, 165))
$shadowCyan = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(190, 46, 230, 255))
$whiteBrush = New-Object System.Drawing.SolidBrush($white)
$dimBrush = New-Object System.Drawing.SolidBrush($dim)

$x = 600.0; $y = 300.0
$bg.DrawString($Title, $fontTitle, $shadowPink, $x - 5, $y + 4, $fmt)
$bg.DrawString($Title, $fontTitle, $shadowCyan, $x + 5, $y - 4, $fmt)
$bg.DrawString($Title, $fontTitle, $whiteBrush, $x, $y, $fmt)
$bg.DrawString($Subtitle, $fontSub, $dimBrush, $x + 4, $y + 96, $fmt)

# Hairline from the wordmark, fading into the scene.
$lineRect = New-Object System.Drawing.Rectangle([int]$x, [int]($y + 150), 760, 4)
$line = New-Object System.Drawing.Drawing2D.LinearGradientBrush(
    $lineRect,
    [System.Drawing.Color]::FromArgb(200, 46, 230, 255),
    [System.Drawing.Color]::FromArgb(0, 46, 230, 255),
    0.0)
$bg.FillRectangle($line, $lineRect)
$line.Dispose()

Save-Canvas $banner $bg (Join-Path $OutDir 'banner.png')
$fontTitle.Dispose(); $fontSub.Dispose(); $shadowPink.Dispose(); $shadowCyan.Dispose()
$whiteBrush.Dispose(); $dimBrush.Dispose(); $fmt.Dispose()

# ---- logo monogram --------------------------------------------------------
$logo, $lg = New-Canvas 512 192
$frame = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(200, 46, 230, 255), 5)
$lg.DrawRectangle($frame, 6, 6, 500, 180)
$frame.Dispose()
$inner = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(120, 255, 62, 165), 2)
$lg.DrawRectangle($inner, 18, 18, 476, 156)
$inner.Dispose()
$fontMonogram = New-Object System.Drawing.Font($family, 108, [System.Drawing.FontStyle]::Bold, [System.Drawing.GraphicsUnit]::Pixel)
$monoFmt = New-Object System.Drawing.StringFormat
$monoFmt.Alignment = 'Center'; $monoFmt.LineAlignment = 'Center'
$logoPink = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(210, 255, 62, 165))
$logoCyan = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(190, 46, 230, 255))
$logoWhite = New-Object System.Drawing.SolidBrush($white)
$lg.DrawString('VR', $fontMonogram, $logoPink, 250, 101, $monoFmt)
$lg.DrawString('VR', $fontMonogram, $logoCyan, 262, 91, $monoFmt)
$lg.DrawString('VR', $fontMonogram, $logoWhite, 256, 96, $monoFmt)
Save-Canvas $logo $lg (Join-Path $OutDir 'logo.png')
$fontMonogram.Dispose(); $monoFmt.Dispose()
$logoPink.Dispose(); $logoCyan.Dispose(); $logoWhite.Dispose()

# ---- menu background ------------------------------------------------------
$bgw = 1920; $bgh = 1080
$background, $bgg = New-Canvas $bgw $bgh
$brect = New-Object System.Drawing.Rectangle(0, 0, $bgw, $bgh)
$bgSky = New-Object System.Drawing.Drawing2D.LinearGradientBrush(
    $brect,
    [System.Drawing.Color]::FromArgb(255, 10, 5, 18),
    [System.Drawing.Color]::FromArgb(255, 4, 2, 8),
    90.0)
$bgg.FillRectangle($bgSky, $brect)
$bgSky.Dispose()
$bgHorizon = [int]($bgh * 0.70)
$bgSunR = [int]($bgh * 0.18)
$bgSunX = [int]($bgw * 0.78)
$bgSunRect = New-Object System.Drawing.Rectangle(($bgSunX - $bgSunR), ($bgHorizon - $bgSunR), ($bgSunR * 2), ($bgSunR * 2))
$bgSunPath = New-Object System.Drawing.Drawing2D.GraphicsPath
$bgSunPath.AddEllipse($bgSunRect)
$bgSun = New-Object System.Drawing.Drawing2D.PathGradientBrush($bgSunPath)
$bgSun.CenterColor = [System.Drawing.Color]::FromArgb(80, 255, 62, 165)
$bgSun.SurroundColors = @([System.Drawing.Color]::FromArgb(0, 46, 230, 255))
$bgg.FillPath($bgSun, $bgSunPath)
$bgSun.Dispose(); $bgSunPath.Dispose()
for ($i = -12; $i -le 12; $i++) {
    $pen = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(26, 46, 230, 255), 2)
    $bgg.DrawLine($pen, $bgSunX, $bgHorizon, $bgSunX + $i * 220, $bgh)
    $pen.Dispose()
}
for ($t = 0.08; $t -lt 1.0; $t += 0.10) {
    $y = $bgHorizon + [int](($bgh - $bgHorizon) * ($t * $t))
    $pen = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(30, 46, 230, 255), 2)
    $bgg.DrawLine($pen, 0, $y, $bgw, $y)
    $pen.Dispose()
}
Save-Canvas $background $bgg (Join-Path $OutDir 'background.png')

# ---- selection bar --------------------------------------------------------
$selW = 128; $selH = 384
$selection, $sg = New-Canvas $selW $selH
$srect = New-Object System.Drawing.Rectangle(0, 0, $selW, $selH)
$selGrad = New-Object System.Drawing.Drawing2D.LinearGradientBrush(
    $srect,
    [System.Drawing.Color]::FromArgb(235, 255, 62, 165),
    [System.Drawing.Color]::FromArgb(150, 46, 230, 255),
    0.0)
$sg.FillRectangle($selGrad, $srect)
$selGrad.Dispose()
Save-Canvas $selection $sg (Join-Path $OutDir 'selection.png')

# ---- description and footer strips ---------------------------------------
foreach ($spec in @(
    @{ Name = 'description.png'; W = 1280; H = 240; Line = $cyan },
    @{ Name = 'footer.png';      W = 1280; H = 96;  Line = $pink }
)) {
    $canvas, $cg = New-Canvas $spec.W $spec.H
    $crect = New-Object System.Drawing.Rectangle(0, 0, $spec.W, $spec.H)
    $cgrad = New-Object System.Drawing.Drawing2D.LinearGradientBrush(
        $crect,
        [System.Drawing.Color]::FromArgb(210, 10, 6, 20),
        [System.Drawing.Color]::FromArgb(150, 5, 4, 11),
        90.0)
    $cg.FillRectangle($cgrad, $crect)
    $cgrad.Dispose()
    $edge = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(150, $spec.Line.R, $spec.Line.G, $spec.Line.B), 2)
    $cg.DrawLine($edge, 0, 1, $spec.W, 1)
    $edge.Dispose()
    Save-Canvas $canvas $cg (Join-Path $OutDir $spec.Name)
}

Write-Host "Vice Neon pack written to $OutDir"
