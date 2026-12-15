# Draws the complete Vice Neon theme pack: banner scene, wordmark lockup,
# menu background, selection bar, description and footer strips.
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
# Kerosene stretches banner_image across the whole menu header: the menu is
# ~0.25 of the window width and the header 0.088 of the window height, so on
# a 16:9 screen the box is ~5.2:1. Draw the scene at that ratio so the sun
# stays round and the grid is not squashed.
# No text lives here: Kerosene centres logo_image on top of this scene, so
# keeping the wordmark in the logo image is what stops the two marks landing
# on each other.
$w = 2560; $h = 492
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
$sunX = [int]($w * 0.90)
$sunR = [int]($h * 0.21)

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
    $bg.DrawLine($pen, $sunX, $horizonY, $sunX + $i * 190, $h)
}
for ($t = 0.06; $t -lt 1.0; $t += 0.09) {
    $y = $horizonY + [int](($h - $horizonY) * ($t * $t))
    $alpha = [int](90 * (1.0 - $t))
    $pen = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb($alpha, 46, 230, 255), 2)
    $bg.DrawLine($pen, 0, $y, $w, $y)
    $pen.Dispose()
}
$gridCyan.Dispose(); $gridPink.Dispose()

# Palms: silhouette only, pushed to the edges so the centred wordmark stays clean.
$silhouette = [System.Drawing.Color]::FromArgb(255, 5, 3, 10)
Draw-Palm $bg ($w * 0.06) $horizonY 225 $silhouette
Draw-Palm $bg ($w * 0.955) $horizonY 150 $silhouette

Save-Canvas $banner $bg (Join-Path $OutDir 'banner.png')

# ---- logo: the wordmark ---------------------------------------------------
# Kerosene draws logo_image centred in the header at 70% of the header
# height (capped at 80% of the menu width), preserving its aspect. So the
# wordmark itself is the logo image, with the subtitle and hairline inside
# the same canvas: nothing else draws over the title.
$family = 'Segoe UI'
$titlePx = 140
$subPx = 46
$fontTitle = New-Object System.Drawing.Font($family, $titlePx, [System.Drawing.FontStyle]::Bold, [System.Drawing.GraphicsUnit]::Pixel)
$fontSub = New-Object System.Drawing.Font($family, $subPx, [System.Drawing.FontStyle]::Regular, [System.Drawing.GraphicsUnit]::Pixel)

# Measure with the same text settings the lockup is drawn in, so the canvas
# hugs the wordmark instead of guessing a width.
$probe, $pg = New-Canvas 10 10
$titleSize = $pg.MeasureString($Title, $fontTitle, 10000)
$subSize = $pg.MeasureString($Subtitle, $fontSub, 10000)
$pg.Dispose(); $probe.Dispose()

$padX = 80
$logoW = [int][Math]::Ceiling([Math]::Max($titleSize.Width, $subSize.Width)) + $padX * 2
$logoH = 300
$logo, $lg = New-Canvas $logoW $logoH
$fmt = New-Object System.Drawing.StringFormat
$fmt.Alignment = 'Center'; $fmt.LineAlignment = 'Center'
$cx = $logoW / 2.0
$titleCy = 118.0
$subCy = 212.0

$shadowPink = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(210, 255, 62, 165))
$shadowCyan = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(190, 46, 230, 255))
$whiteBrush = New-Object System.Drawing.SolidBrush($white)
$dimBrush = New-Object System.Drawing.SolidBrush($dim)

$lg.DrawString($Title, $fontTitle, $shadowPink, ($cx - 5), ($titleCy + 4), $fmt)
$lg.DrawString($Title, $fontTitle, $shadowCyan, ($cx + 5), ($titleCy - 4), $fmt)
$lg.DrawString($Title, $fontTitle, $whiteBrush, $cx, $titleCy, $fmt)
$lg.DrawString($Subtitle, $fontSub, $dimBrush, $cx, $subCy, $fmt)

# Hairline under the subtitle, fading out at both ends.
$hairW = [int]([Math]::Min(760, $logoW * 0.5))
$hairX = [int](($logoW - $hairW) / 2)
$hairY = 252
$half = [int]($hairW / 2)
$leftRect = New-Object System.Drawing.Rectangle($hairX, $hairY, $half, 3)
$leftLine = New-Object System.Drawing.Drawing2D.LinearGradientBrush(
    $leftRect,
    [System.Drawing.Color]::FromArgb(0, 46, 230, 255),
    [System.Drawing.Color]::FromArgb(200, 46, 230, 255),
    0.0)
$lg.FillRectangle($leftLine, $leftRect)
$leftLine.Dispose()
$rightRect = New-Object System.Drawing.Rectangle(($hairX + $half), $hairY, ($hairW - $half), 3)
$rightLine = New-Object System.Drawing.Drawing2D.LinearGradientBrush(
    $rightRect,
    [System.Drawing.Color]::FromArgb(200, 46, 230, 255),
    [System.Drawing.Color]::FromArgb(0, 46, 230, 255),
    0.0)
$lg.FillRectangle($rightLine, $rightRect)
$rightLine.Dispose()

Save-Canvas $logo $lg (Join-Path $OutDir 'logo.png')
$fontTitle.Dispose(); $fontSub.Dispose(); $fmt.Dispose()
$shadowPink.Dispose(); $shadowCyan.Dispose(); $whiteBrush.Dispose(); $dimBrush.Dispose()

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
