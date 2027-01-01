# Draws the bottom screen's pages (port/3ds/art/*.png, 320 x 240) on Windows: shapes at four times the size, reduced, then
# the texts at their own size. link.py puts the pictures in the program and port/3ds/src/panel.c shows them; each page has
# a second picture with every button lit, from which the pressed ones are taken. Run it only to change the design; keep the
# places in step with panel.c's table.
Add-Type -AssemblyName System.Drawing
$ErrorActionPreference = 'Stop'
$art = Join-Path (Split-Path $PSScriptRoot) 'art'
$K = 4
function Rgb([string]$h, [int]$a = 255) { [System.Drawing.Color]::FromArgb($a, [Convert]::ToInt32($h.Substring(0, 2), 16), [Convert]::ToInt32($h.Substring(2, 2), 16), [Convert]::ToInt32($h.Substring(4, 2), 16)) }
function New-Path([float]$x, [float]$y, [float]$w, [float]$h, [float]$r) {
    $p = New-Object System.Drawing.Drawing2D.GraphicsPath
    $x *= $K; $y *= $K; $w *= $K; $h *= $K; $d = 2 * $r * $K
    $p.AddArc($x, $y, $d, $d, 180, 90); $p.AddArc($x + $w - $d, $y, $d, $d, 270, 90)
    $p.AddArc($x + $w - $d, $y + $h - $d, $d, $d, 0, 90); $p.AddArc($x, $y + $h - $d, $d, $d, 90, 90)
    $p.CloseFigure(); $p
}
function Add-Box([float]$x, [float]$y, [float]$w, [float]$h, [float]$r, [string]$top, [string]$bottom, [string]$edge = '', [float]$line = 1, [int]$alpha = 255) {
    $p = New-Path $x $y $w $h $r
    $rect = New-Object System.Drawing.RectangleF(($x * $K), ($y * $K - 1), ($w * $K), ($h * $K + 2))
    $b = New-Object System.Drawing.Drawing2D.LinearGradientBrush($rect, (Rgb $top $alpha), (Rgb $bottom $alpha), 90)
    $script:g.FillPath($b, $p)
    if ($edge) { $script:g.DrawPath((New-Object System.Drawing.Pen((Rgb $edge), ($line * $K))), $p) }
}
$script:texts = @()
function Add-Text([string]$s, [float]$x, [float]$y, [float]$size, [string]$color = 'FFFFFF', [string]$align = 'Center', [string]$font = 'Bahnschrift SemiBold') {
    $script:texts += , @($s, $x, $y, $size, $color, $align, $font)
}
# a round button of the console / a shoulder button, dark or lit
function Add-Round([string]$s, [float]$cx, [float]$cy, [float]$r, [string]$c1, [string]$c2, [string]$ink = 'FFFFFF') {
    if ($script:lit) { Add-Box ($cx - $r - 2) ($cy - $r - 2) (2 * $r + 4) (2 * $r + 4) ($r + 2) 'FFFFFF' 'FFF3C0'; $c1 = 'FFFFFF'; $ink = $c2 }
    else { Add-Box ($cx - $r) ($cy - $r + 1.5) (2 * $r) (2 * $r) $r '05070F' '05070F' '' 0 150 }
    Add-Box ($cx - $r) ($cy - $r) (2 * $r) (2 * $r) $r $c1 $(if ($script:lit) { 'FFE9A0' } else { $c2 })
    Add-Text $s $cx ($cy + 0.5) ($r * 1.25) $ink
}
function Add-Key([string]$s, [float]$x, [float]$y, [float]$w = 30, [float]$h = 17) {
    if ($script:lit) { Add-Box ($x - 2) ($y - 2) ($w + 4) ($h + 4) 7 'FFFFFF' 'FFF3C0'; Add-Box $x $y $w $h 5 'FFFFFF' 'FFD968'; Add-Text $s ($x + $w / 2) ($y + $h / 2 + 0.5) 12 '7A3A00' }
    else { Add-Box $x ($y + 1.5) $w $h 5 '05070F' '05070F' '' 0 150; Add-Box $x $y $w $h 5 'F3F6FF' 'B9C4E2'; Add-Text $s ($x + $w / 2) ($y + $h / 2 + 0.5) 12 '1B2550' }
}
function Add-Stick([float]$cx, [float]$cy, [float]$r) {
    $c1 = '8794BC'; $c2 = '4A567F'
    if ($script:lit) { Add-Box ($cx - $r - 2) ($cy - $r - 2) (2 * $r + 4) (2 * $r + 4) ($r + 2) 'FFFFFF' 'FFF3C0'; $c1 = 'FFFFFF'; $c2 = 'FFD968' }
    else { Add-Box ($cx - $r) ($cy - $r + 1.5) (2 * $r) (2 * $r) $r '05070F' '05070F' '' 0 150 }
    Add-Box ($cx - $r) ($cy - $r) (2 * $r) (2 * $r) $r $c2 $c1
    $i = $r * 0.68
    Add-Box ($cx - $i) ($cy - $i) (2 * $i) (2 * $i) $i $c1 $c2
}
function Add-Cross([float]$cx, [float]$cy, [float]$r) {
    $c1 = 'F3F6FF'; $c2 = 'B9C4E2'; $a = $r * 0.36
    if ($script:lit) { $c2 = 'FFD968'; Add-Box ($cx - $a - 2) ($cy - $r - 2) (2 * $a + 4) (2 * $r + 4) 4 'FFFFFF' 'FFFFFF'; Add-Box ($cx - $r - 2) ($cy - $a - 2) (2 * $r + 4) (2 * $a + 4) 4 'FFFFFF' 'FFFFFF' }
    Add-Box ($cx - $a) ($cy - $r) (2 * $a) (2 * $r) 2.5 $c1 $c2
    Add-Box ($cx - $r) ($cy - $a) (2 * $r) (2 * $a) 2.5 $c1 $c2
    Add-Box ($cx - $a + 0.5) ($cy - $a) (2 * $a - 1) (2 * $a) 0.5 'D8DFF2' 'D8DFF2'
}
function Add-Card([float]$x, [float]$y, [float]$w, [float]$h) { Add-Box $x $y $w $h 9 '2B3870' '202A58' '43528F' 1 }
function New-Page([string]$name, [bool]$lit, [string]$title, [scriptblock]$draw) {
    $script:lit = $lit; $script:texts = @()
    $big = New-Object System.Drawing.Bitmap((320 * $K), (240 * $K))
    $script:g = [System.Drawing.Graphics]::FromImage($big)
    $g.SmoothingMode = 'AntiAlias'; $g.PixelOffsetMode = 'HighQuality'
    $all = New-Object System.Drawing.RectangleF(0, -1, (320 * $K), (240 * $K + 2))
    $g.FillRectangle((New-Object System.Drawing.Drawing2D.LinearGradientBrush($all, (Rgb '1A2350'), (Rgb '0B1029'), 90)), $all)
    # the band above, with a slanted end
    $p = New-Object System.Drawing.Drawing2D.GraphicsPath
    $p.AddPolygon([System.Drawing.PointF[]]@((New-Object System.Drawing.PointF(0, 0)), (New-Object System.Drawing.PointF((150 * $K), 0)), (New-Object System.Drawing.PointF((134 * $K), (24 * $K))), (New-Object System.Drawing.PointF(0, (24 * $K)))))
    $r = New-Object System.Drawing.RectangleF(0, -1, (150 * $K), (24 * $K + 2))
    $g.FillPath((New-Object System.Drawing.Drawing2D.LinearGradientBrush($r, (Rgb 'FFB02E'), (Rgb 'F0650A'), 90)), $p)
    Add-Text $title 12 12.5 15 'FFFFFF' 'Near' 'Bahnschrift'
    & $draw
    $img = New-Object System.Drawing.Bitmap(320, 240, [System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
    $s = [System.Drawing.Graphics]::FromImage($img)
    $s.InterpolationMode = 'HighQualityBicubic'; $s.PixelOffsetMode = 'HighQuality'
    $s.DrawImage($big, (New-Object System.Drawing.Rectangle(0, 0, 320, 240)))
    $s.TextRenderingHint = 'AntiAliasGridFit'
    foreach ($t in $script:texts) {
        $f = New-Object System.Drawing.StringFormat([System.Drawing.StringFormat]::GenericTypographic)
        $f.Alignment = $t[5]; $f.LineAlignment = 'Center'
        $s.DrawString($t[0], (New-Object System.Drawing.Font($t[6], $t[3], [System.Drawing.FontStyle]::Bold, 'Pixel')), (New-Object System.Drawing.SolidBrush((Rgb $t[4]))), $t[1], $t[2], $f)
    }
    $img.Save((Join-Path $art "$name.png"), [System.Drawing.Imaging.ImageFormat]::Png)
}
$soft = 'DDE4FA'
$fight = {
    Add-Key 'START' 208 4 46 16; Add-Text 'Pausa' 260 12.5 13 $soft 'Near'
    Add-Card 6 29 132 100
    Add-Stick 26 45 11; Add-Text 'Moverse' 47 45.5 13 $soft 'Near'
    Add-Key 'L' 11 62; Add-Text "Fijar rival" 47 71 13 $soft 'Near'
    Add-Key 'ZL' 11 84; Add-Text 'Cargar ki' 47 93 13 $soft 'Near'
    Add-Key 'R' 11 106 20; Add-Text 'Subir' 35 115 13 $soft 'Near'
    Add-Key 'ZR' 71 106 26; Add-Text 'Bajar' 101 115 13 $soft 'Near'
    Add-Card 144 29 170 100
    Add-Round 'X' 229 55 11.5 '6FA8FF' '2A5FD0'; Add-Text "R$([char]0xE1)faga de ki" 229 37 12 $soft
    Add-Round 'Y' 206 79 11.5 '6FDB7E' '1E9A3C'; Add-Text 'Golpear' 191 79.5 12 $soft 'Far'
    Add-Round 'A' 252 79 11.5 'FF7A6B' 'D02A24'; Add-Text 'Defensa' 267 79.5 12 $soft 'Near'
    Add-Round 'B' 229 103 11.5 'FFD65A' 'E09A08'; Add-Text 'Impulso' 229 121.5 12 $soft
    Add-Key 'ZL' 8 137 24 16; Add-Text '+' 37.5 144 14 'FFB02E'; Add-Round 'X' 51 145 8.5 '6FA8FF' '2A5FD0'; Add-Text "T$([char]0xE9)cnica especial" 64 145.5 12 $soft 'Near'
    Add-Key 'ZL' 184 137 24 16; Add-Text '+' 213.5 144 14 'FFB02E'; Add-Round 'A' 227 145 8.5 'FF7A6B' 'D02A24'; Add-Text 'Habilidad' 240 145.5 12 $soft 'Near'
    if ($script:lit) { Add-Box 6 164 192 71 13 'FFFFFF' 'FFE28A' 'FFFFFF' 2; Add-Box 206 164 108 71 13 'FFFFFF' 'A9D2FF' 'FFFFFF' 2; $i1 = 'B84300'; $i2 = '174A9C' }
    else {
        Add-Box 6 166 192 70 13 '05070F' '05070F' '' 0 150; Add-Box 206 166 108 70 13 '05070F' '05070F' '' 0 150
        Add-Box 6 163 192 70 13 'FFB02E' 'EE5A0A' 'FFD88A' 1.5; Add-Box 206 163 108 70 13 '5AA5FF' '1F56C4' 'A9D2FF' 1.5; $i1 = 'FFFFFF'; $i2 = 'FFFFFF'
    }
    Add-Text 'TRANSFORMAR' 102 190 22 $i1 'Center' 'Bahnschrift'
    Add-Text "Mant$([char]0xE9)n + direcci$([char]0xF3)n: fusi$([char]0xF3)n" 102 213 12 $i1
    Add-Text 'CAMBIAR' 260 186 17 $i2 'Center' 'Bahnschrift'; Add-Text 'LUCHADOR' 260 203 17 $i2 'Center' 'Bahnschrift'
    Add-Text 'en equipo' 260 220 12 $i2
}
$menu = {
    Add-Text 'HOME: salir del juego' 310 12.5 12 'A9B6DE' 'Far'
    Add-Card 10 36 146 120; Add-Card 164 36 146 120
    Add-Stick 50 82 21; Add-Cross 113 82 21
    Add-Text 'Elegir' 83 132 20 'FFFFFF'
    Add-Round 'A' 200 72 19 'FF7A6B' 'D02A24'; Add-Text 'Aceptar' 228 72.5 19 'FFFFFF' 'Near'
    Add-Round 'B' 200 120 19 'FFD65A' 'E09A08'; Add-Text 'Volver' 228 120.5 19 'FFFFFF' 'Near'
    Add-Text "Im$([char]0xE1)genes por segundo (toca para elegir)" 160 170 13 $soft
    foreach ($c in @(@(10, '30', 'FPS', 'parejo y estable'), @(164, '60', 'FPS', "m$([char]0xE1)s fluido"))) {
        if ($script:lit) { Add-Box $c[0] 184 146 48 11 'FFB02E' 'EE5A0A' 'FFFFFF' 2; $i1 = 'FFFFFF'; $i2 = 'FFFFFF' }
        else { Add-Box $c[0] 184 146 48 11 '2B3870' '202A58' '43528F' 1.2; $i1 = '8C9ACB'; $i2 = '8C9ACB' }
        Add-Text $c[1] ($c[0] + 54) 200 24 $i1 'Center' 'Bahnschrift'; Add-Text $c[2] ($c[0] + 91) 201.5 15 $i1 'Center' 'Bahnschrift'
        Add-Text $c[3] ($c[0] + 73) 221 12 $i2
    }
}
New-Page 'fight' $false 'COMBATE' $fight; New-Page 'fight_lit' $true 'COMBATE' $fight
New-Page 'menu' $false "MEN$([char]0xDA)" $menu; New-Page 'menu_lit' $true "MEN$([char]0xDA)" $menu
