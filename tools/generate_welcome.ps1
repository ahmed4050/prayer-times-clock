Add-Type -AssemblyName System.Drawing
$outputDir = Join-Path $PSScriptRoot '../welcome-assets'
New-Item -ItemType Directory -Force -Path $outputDir | Out-Null
function Render-Line($text, $name, $size) {
    $bitmap = New-Object System.Drawing.Bitmap 296,80
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $graphics.Clear([System.Drawing.Color]::Transparent)
    $graphics.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit
    $font = New-Object System.Drawing.Font 'Tahoma',$size,([System.Drawing.FontStyle]::Bold),([System.Drawing.GraphicsUnit]::Pixel)
    $format = New-Object System.Drawing.StringFormat
    $format.Alignment = [System.Drawing.StringAlignment]::Center
    $format.LineAlignment = [System.Drawing.StringAlignment]::Center
    $format.FormatFlags = [System.Drawing.StringFormatFlags]::DirectionRightToLeft
    $rect = New-Object System.Drawing.RectangleF 0,0,296,80
    $graphics.DrawString($text,$font,[System.Drawing.Brushes]::White,$rect,$format)
    $bitmap.Save((Join-Path $outputDir "$name.png"),[System.Drawing.Imaging.ImageFormat]::Png)
    $font.Dispose(); $graphics.Dispose(); $bitmap.Dispose(); $format.Dispose()
}
Render-Line 'أحمد القصابي' 'name' 39
Render-Line 'يرحب بكم' 'welcome' 43
