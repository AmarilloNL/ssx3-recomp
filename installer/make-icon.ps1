# Draws the setup's icon (original artwork, in the look of the game's F1 settings menu: the
# header's deep sky blue, a snowy slope, the menu's hollow orange band and a bold "3" in Nunito
# ExtraBold, third_party\fonts) and writes installer\ssx3.ico with sizes 16-256.
Add-Type -AssemblyName System.Drawing
$sizes = 16, 20, 24, 32, 40, 48, 64, 128, 256
$fonts = New-Object System.Drawing.Text.PrivateFontCollection
$fonts.AddFontFile((Resolve-Path "$PSScriptRoot\..\third_party\fonts\Nunito-ExtraBold.ttf"))
$nunito = $fonts.Families[0]
function C($r, $g, $b, $a = 255) { [System.Drawing.Color]::FromArgb($a, $r, $g, $b) }

function Draw([int]$n) {
    $bmp = New-Object System.Drawing.Bitmap $n, $n
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'
    $g.Clear([System.Drawing.Color]::Transparent)
    $s = $n / 256.0
    function P($x, $y) { New-Object System.Drawing.PointF ([float]($x * $s)), ([float]($y * $s)) }

    # Rounded tile: the header's blue, lighter towards the top right.
    $r = 52 * $s
    $tile = New-Object System.Drawing.Drawing2D.GraphicsPath
    $tile.AddArc(0, 0, 2 * $r, 2 * $r, 180, 90)
    $tile.AddArc($n - 2 * $r - 1, 0, 2 * $r, 2 * $r, 270, 90)
    $tile.AddArc($n - 2 * $r - 1, $n - 2 * $r - 1, 2 * $r, 2 * $r, 0, 90)
    $tile.AddArc(0, $n - 2 * $r - 1, 2 * $r, 2 * $r, 90, 90)
    $tile.CloseFigure()
    $bg = New-Object System.Drawing.Drawing2D.LinearGradientBrush (P 0 256), (P 256 0), (C 30 70 118), (C 96 156 206)
    $g.FillPath($bg, $tile)
    $g.SetClip($tile)

    # A snowy slope across the bottom, in the menu's sky colours.
    $slope = New-Object System.Drawing.Drawing2D.GraphicsPath
    $slope.AddBezier((P -10 190), (P 70 150), (P 150 215), (P 270 150))
    $slope.AddLine((P 270 150), (P 270 270))
    $slope.AddLine((P 270 270), (P -10 270))
    $slope.CloseFigure()
    $snow = New-Object System.Drawing.Drawing2D.LinearGradientBrush (P 0 150), (P 0 256), (C 236 246 253), (C 168 208 236)
    $g.FillPath($snow, $slope)

    # The menu's hollow orange band: two strokes down the left, round the corner, along the bottom.
    if ($n -ge 24) {
        $pen = New-Object System.Drawing.Pen (C 237 110 20), ([float](11 * $s))
        foreach ($k in 0, 1) {
            $x = (22 + 24 * $k) * $s; $y = (234 - 24 * $k) * $s; $rr = (50 - 24 * $k) * $s
            $p = New-Object System.Drawing.Drawing2D.GraphicsPath
            $p.AddLine([float]$x, [float]((40 + 24 * $k) * $s), [float]$x, [float]($y - $rr))
            $p.AddArc([float]$x, [float]($y - 2 * $rr), [float](2 * $rr), [float](2 * $rr), 180, -90)
            $p.AddLine([float]($x + $rr), [float]$y, [float]((216 - 24 * $k) * $s), [float]$y)
            $g.DrawPath($pen, $p)
        }
    }
    $g.ResetClip()

    # The "3": white with the menu's dark ink edge, and an orange drop.
    $size = 196 * $s
    $path = New-Object System.Drawing.Drawing2D.GraphicsPath
    $fmt = [System.Drawing.StringFormat]::GenericTypographic
    $path.AddString('3', $nunito, 0, $size, (P 0 0), $fmt)
    $b = $path.GetBounds()
    $m = New-Object System.Drawing.Drawing2D.Matrix
    $m.Translate([float](($n - $b.Width) / 2 - $b.X + 14 * $s), [float](($n - $b.Height) / 2 - $b.Y - 14 * $s))
    $path.Transform($m)
    $drop = $path.Clone(); $dm = New-Object System.Drawing.Drawing2D.Matrix; $dm.Translate([float](7 * $s), [float](8 * $s)); $drop.Transform($dm)
    $g.FillPath((New-Object System.Drawing.SolidBrush (C 184 71 10)), $drop)
    if ($n -ge 24) {
        $edge = New-Object System.Drawing.Pen (C 18 36 61), ([float](12 * $s))
        $edge.LineJoin = 'Round'
        $g.DrawPath($edge, $path)
    }
    $g.FillPath((New-Object System.Drawing.SolidBrush (C 255 255 255)), $path)
    $g.Dispose()
    return $bmp
}

$images = foreach ($n in $sizes) {
    $bmp = Draw $n
    $ms = New-Object System.IO.MemoryStream
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
    , $ms.ToArray()
}

# ICO container with PNG-compressed entries (supported since Windows Vista).
$out = New-Object System.IO.MemoryStream
$w = New-Object System.IO.BinaryWriter $out
$w.Write([uint16]0); $w.Write([uint16]1); $w.Write([uint16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $n = $sizes[$i]
    $w.Write([byte]($(if ($n -ge 256) { 0 } else { $n }))); $w.Write([byte]($(if ($n -ge 256) { 0 } else { $n })))
    $w.Write([byte]0); $w.Write([byte]0); $w.Write([uint16]1); $w.Write([uint16]32)
    $w.Write([uint32]$images[$i].Length); $w.Write([uint32]$offset)
    $offset += $images[$i].Length
}
foreach ($img in $images) { $w.Write($img) }
[System.IO.File]::WriteAllBytes("$PSScriptRoot\ssx3.ico", $out.ToArray())
# A preview of every size, for checking the artwork.
$sheet = New-Object System.Drawing.Bitmap 760, 270
$sg = [System.Drawing.Graphics]::FromImage($sheet); $sg.Clear((C 240 240 240)); $x = 4
foreach ($n in 256, 128, 64, 48, 32, 24, 16) { $b = Draw $n; $sg.DrawImage($b, $x, 4, $n, $n); $x += $n + 8; $b.Dispose() }
$sg.Dispose(); $sheet.Save("$env:TEMP\ssx3-icon-preview.png", [System.Drawing.Imaging.ImageFormat]::Png); $sheet.Dispose()
Get-Item "$PSScriptRoot\ssx3.ico" | Select-Object Name, Length
