# Build the Windows icon from the original transparent PNG.
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$source=[Drawing.Image]::FromFile((Join-Path $PSScriptRoot 'zfm-icon.png'))
$sizes=16,20,24,32,40,48,64,96,128,256
$frames=[Collections.Generic.List[byte[]]]::new()
try {
    foreach($size in $sizes){
        $bitmap=[Drawing.Bitmap]::new($size,$size,[Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $canvas=[Drawing.Graphics]::FromImage($bitmap)
        $bytes=[IO.MemoryStream]::new()
        try {
            $canvas.InterpolationMode=[Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
            $canvas.PixelOffsetMode=[Drawing.Drawing2D.PixelOffsetMode]::HighQuality
            $canvas.DrawImage($source,0,0,$size,$size)
            # Snap the zipper to whole pixels for small taskbar and list icons.
            if($size -le 48){
                $x=[int][Math]::Floor(0.72*$size)
                $width=[Math]::Max(3,[int][Math]::Ceiling(0.12*$size))
                $step=[Math]::Max(1,[int]($size/20))
                $top=[int]($size*0.42)
                $height=[int]($size*0.22)
                $canvas.PixelOffsetMode=[Drawing.Drawing2D.PixelOffsetMode]::None
                $canvas.FillRectangle([Drawing.Brushes]::MidnightBlue,$x,0,$width,$size)
                for($y=0;$y -lt $size;$y+=2*$step){
                    $canvas.FillRectangle([Drawing.Brushes]::LightSteelBlue,$x,$y,($width-1),$step)
                    $canvas.FillRectangle([Drawing.Brushes]::Silver,($x+1),($y+$step),($width-1),$step)
                }
                $canvas.FillRectangle([Drawing.Brushes]::MidnightBlue,$x,($top-1),$width,($height+2))
                $canvas.FillRectangle([Drawing.Brushes]::WhiteSmoke,$x,$top,$width,$height)
                $canvas.FillRectangle([Drawing.Brushes]::MidnightBlue,($x+1),($top+$height-$step-1),($width-2),$step)
            }
            $bitmap.Save($bytes,[Drawing.Imaging.ImageFormat]::Png)
            $frames.Add($bytes.ToArray())
        } finally { $canvas.Dispose(); $bitmap.Dispose(); $bytes.Dispose() }
    }
} finally { $source.Dispose() }
$stream=[IO.MemoryStream]::new()
$writer=[IO.BinaryWriter]::new($stream)
try {
    $writer.Write([uint16]0)
    $writer.Write([uint16]1)
    $writer.Write([uint16]$frames.Count)
    $offset=6+16*$frames.Count
    for($i=0;$i -lt $frames.Count;++$i){
        $n=[byte]($sizes[$i] % 256)
        $writer.Write($n)
        $writer.Write($n)
        $writer.Write([uint16]0)
        $writer.Write([uint16]1)
        $writer.Write([uint16]32)
        $writer.Write([uint32]$frames[$i].Length)
        $writer.Write([uint32]$offset)
        $offset+=$frames[$i].Length
    }
    foreach($frame in $frames){$writer.Write($frame)}
    $writer.Flush()
    [IO.File]::WriteAllBytes((Join-Path $PSScriptRoot 'zfm-icon.ico'),$stream.ToArray())
} finally { $writer.Dispose(); $stream.Dispose() }
