# Draw a shared, transparent Game Saver icon for the desktop app and installer.
param([Parameter(Mandatory)][string]$Destination)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
function Get-BrandColor([string]$RGB) { [Drawing.ColorTranslator]::FromHtml('#'+$RGB) }
function New-BrandBrush([string]$RGB) { [Drawing.SolidBrush]::new((Get-BrandColor $RGB)) }
function New-WizardEmblem {
    $symbol=[Drawing.Bitmap]::new(512,512,[Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $c=[Drawing.Graphics]::FromImage($symbol)
    $c.SmoothingMode=[Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $c.ScaleTransform(2,2)
    $navy=New-BrandBrush '082f64'
    $white=New-BrandBrush 'ffffff'
    $blue=New-BrandBrush '164dae'
    $teal=New-BrandBrush '04bbc6'
    $bk=New-BrandBrush 'f1fbff'
    $outline=[Drawing.Pen]::new((Get-BrandColor '082f64'),6.0)
    $outline.LineJoin=[Drawing.Drawing2D.LineJoin]::Round
    $sweep=[Drawing.Pen]::new((Get-BrandColor '1756bb'),14.0)
    $sweep.EndCap='Round'
    $c.FillEllipse($bk,0,0,256,256)
    $c.DrawArc($sweep,26,26,204,204,194,144)
    $sweep.Color=Get-BrandColor '04bbc6'
    $c.DrawArc($sweep,26,26,204,204,14,144)
    $c.FillPolygon($blue,[Drawing.Point[]]@([Drawing.Point]::new(8,94),[Drawing.Point]::new(50,94),[Drawing.Point]::new(29,124)))
    $c.FillPolygon($teal,[Drawing.Point[]]@([Drawing.Point]::new(248,162),[Drawing.Point]::new(206,162),[Drawing.Point]::new(227,132)))
    $path=[Drawing.Drawing2D.GraphicsPath]::new()
    $path.AddArc(62,56,20,20,180,90)
    $path.AddLine(72,56,111,56)
    $path.AddLine(111,56,125,70)
    $path.AddArc(174,70,20,20,270,90)
    $path.AddLine(194,80,187,163)
    $path.AddLine(187,163,69,163)
    $path.CloseFigure()
    $c.FillPath($blue,$path)
    $c.DrawPath($outline,$path)
    $path.Reset()
    $path.AddArc(56,85,22,22,180,90)
    $path.AddLine(67,85,122,85)
    $path.AddLine(122,85,137,74)
    $path.AddArc(178,74,22,22,270,90)
    $path.AddLine(200,85,188,159)
    $path.AddLine(188,159,68,159)
    $path.CloseFigure()
    $grad=[Drawing.Drawing2D.LinearGradientBrush]::new([Drawing.Rectangle]::new(55,74,145,85),(Get-BrandColor '18cede'),(Get-BrandColor '1198f7'),65.0)
    $c.FillPath($grad,$path);$c.DrawPath($outline,$path)
    $c.FillRectangle($white,102,100,52,43)
    $c.DrawRectangle($outline,102,100,52,43)
    $c.FillRectangle($navy,117,100,22,15)
    $c.FillRectangle($white,126,101,7,8)
    $path.Reset()
    $path.AddBezier(81,134,62,135,50,168,52,189)
    $path.AddBezier(52,189,55,211,75,213,89,196)
    $path.AddLine(89,196,101,183)
    $path.AddLine(101,183,155,183)
    $path.AddLine(155,183,167,196)
    $path.AddBezier(167,196,181,213,201,211,204,189)
    $path.AddBezier(204,189,206,168,194,135,175,134)
    $path.AddBezier(175,134,167,132,156,134,146,137)
    $path.AddLine(146,137,110,137)
    $path.AddBezier(110,137,100,134,89,132,81,134)
    $path.CloseFigure()
    $c.FillPath($white,$path);$c.DrawPath($outline,$path)
    $plus=[Drawing.Pen]::new((Get-BrandColor '082f64'),9.0)
    $plus.StartCap='Round';$plus.EndCap='Round'
    $c.DrawLine($plus,78,162,98,162);$c.DrawLine($plus,88,152,88,172)
    $c.FillEllipse($blue,161,145,11,11)
    $c.FillEllipse($blue,161,167,11,11)
    $c.FillEllipse($teal,150,156,11,11)
    $c.FillEllipse($teal,172,156,11,11)
    foreach ($o in @($c,$navy,$white,$blue,$teal,$bk,$outline,$sweep,$path,$grad,$plus)){$o.Dispose()}
    return $symbol
}
$icon=New-WizardEmblem
$icon.Save((Join-Path $Destination 'emblem.png'),[Drawing.Imaging.ImageFormat]::Png)

# Use the same alpha channel for the title bar, taskbar and Setup executable.
$sizes=@(16,20,24,32,40,48,64,96,128,256)
$ico=[IO.BinaryWriter]::new([IO.File]::Create((Join-Path $Destination 'wizard.ico')))
try {
    $ico.Write([uint16]0);$ico.Write([uint16]1);$ico.Write([uint16]$sizes.Count)
    $offset=6+16*$sizes.Count
    $layers=foreach($size in $sizes) {
        $bitmap=[Drawing.Bitmap]::new($size,$size,[Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $canvas=[Drawing.Graphics]::FromImage($bitmap)
        $canvas.InterpolationMode=[Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
        $canvas.PixelOffsetMode=[Drawing.Drawing2D.PixelOffsetMode]::HighQuality
        $canvas.DrawImage($icon,0,0,$size,$size)
        $buf=[IO.MemoryStream]::new()
        $bitmap.Save($buf,[Drawing.Imaging.ImageFormat]::Png)
        $ico.Write([byte]($size % 256));$ico.Write([byte]($size % 256));$ico.Write([uint16]0)
        $ico.Write([uint16]1);$ico.Write([uint16]32)
        $ico.Write([uint32]$buf.Length);$ico.Write([uint32]$offset)
        $offset+=$buf.Length
        ,$buf.ToArray()
        $buf.Dispose();$canvas.Dispose();$bitmap.Dispose()
    }
    foreach($layer in $layers){$ico.Write([byte[]]$layer)}
} finally {$ico.Dispose()}
$icon.Dispose()
