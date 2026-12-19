param([Parameter(Mandatory)][string]$Output)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
function Point([single]$x,[single]$y) { [Drawing.PointF]::new($x,$y) }
foreach ($kind in 'app','setup') {
    $sizes=16,20,24,28,32,40,48,64,128,256
    $frames=[Collections.Generic.List[byte[]]]::new()
    foreach ($size in $sizes) {
        $bitmap=[Drawing.Bitmap]::new($size,$size)
        $g=[Drawing.Graphics]::FromImage($bitmap)
        $pen=[Drawing.Pen]::new([Drawing.Color]::White,2)
        $pen.StartCap=$pen.EndCap=[Drawing.Drawing2D.LineCap]::Round
        $pen.LineJoin=[Drawing.Drawing2D.LineJoin]::Round
        $path=[Drawing.Drawing2D.GraphicsPath]::new()
        $bounds=[Drawing.RectangleF]::new(1,1,30,30)
        $colors=if ($kind -eq 'app') { '#365CE9','#1950A1' } else { '#16A18F','#05675F' }
        $brush=[Drawing.Drawing2D.LinearGradientBrush]::new($bounds,[Drawing.ColorTranslator]::FromHtml($colors[0]),[Drawing.ColorTranslator]::FromHtml($colors[1]),55)
        $stream=[IO.MemoryStream]::new()
        try {
            $g.SmoothingMode=[Drawing.Drawing2D.SmoothingMode]::AntiAlias
            $g.ScaleTransform($size/32.0,$size/32.0)
            $path.AddArc(1,1,14,14,180,90); $path.AddArc(17,1,14,14,270,90)
            $path.AddArc(17,17,14,14,0,90); $path.AddArc(1,17,14,14,90,90); $path.CloseFigure()
            $g.FillPath($brush,$path)
            if ($kind -eq 'app') {
                $g.DrawLines($pen,[Drawing.PointF[]]@((Point 7 13),(Point 11 13),(Point 16 9),(Point 16 23),(Point 11 19),(Point 7 19),(Point 7 13)))
                $g.DrawLines($pen,[Drawing.PointF[]]@((Point 20 11),(Point 26 11),(Point 24 9)))
                $g.DrawLine($pen,(Point 26 11),(Point 24 13))
                $g.DrawLines($pen,[Drawing.PointF[]]@((Point 26 21),(Point 20 21),(Point 22 19)))
                $g.DrawLine($pen,(Point 20 21),(Point 22 23))
            } else {
                $g.DrawLines($pen,[Drawing.PointF[]]@((Point 8 19),(Point 8 24),(Point 24 24),(Point 24 19)))
                $g.DrawLine($pen,(Point 16 7),(Point 16 18))
                $g.DrawLines($pen,[Drawing.PointF[]]@((Point 12 14),(Point 16 18),(Point 20 14)))
            }
            $bitmap.Save($stream,[Drawing.Imaging.ImageFormat]::Png)
            $frames.Add($stream.ToArray())
        } finally { $g.Dispose(); $bitmap.Dispose(); $brush.Dispose(); $path.Dispose(); $pen.Dispose(); $stream.Dispose() }
    }
    $writer=[IO.BinaryWriter]::new([IO.File]::Create((Join-Path $Output "$kind.ico")))
    try {
        $writer.Write([uint16]0); $writer.Write([uint16]1); $writer.Write([uint16]$sizes.Count)
        $offset=6+16*$sizes.Count
        for($i=0;$i -lt $sizes.Count;$i++) {
            $size=[byte]($sizes[$i]%256)
            $writer.Write($size); $writer.Write($size); $writer.Write([uint16]0); $writer.Write([uint16]1); $writer.Write([uint16]32)
            $writer.Write([uint32]$frames[$i].Length); $writer.Write([uint32]$offset)
            $offset+=$frames[$i].Length
        }
        foreach($frame in $frames) { $writer.Write($frame) }
    } finally { $writer.Dispose() }
}
