# Draws the built-in placeholder portraits: neutral bust silhouettes (transparent PNG, looking left), so no
# character is drawn as someone they are not. Replace them with real art in a portrait pack (docs/packs.md).
# usage: powershell -ExecutionPolicy Bypass -File tools\make-placeholders.ps1
Add-Type -AssemblyName System.Drawing
$root = Resolve-Path (Join-Path $PSScriptRoot "..\packs\ostimvn-placeholders")

function New-Bust([string]$path, [double]$shoulder, [string]$top, [string]$bottom) {
	$w = 700; $h = 1100
	$bmp = New-Object System.Drawing.Bitmap $w, $h, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
	$g = [System.Drawing.Graphics]::FromImage($bmp)
	$g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
	$g.Clear([System.Drawing.Color]::Transparent)
	$cx = 350.0
	$p = New-Object System.Drawing.Drawing2D.GraphicsPath
	# head: a little forward (left), as a figure looking left
	$p.AddEllipse([single]($cx - 120 - 14), [single]250, [single]240, [single]290)
	# neck and shoulders down to the bottom edge
	$s = $shoulder
	$body = New-Object System.Drawing.Drawing2D.GraphicsPath
	$body.AddBezier([single]($cx - 62), [single]500, [single]($cx - 60), [single]580, [single]($cx - 80), [single]620, [single]($cx - 150 * $s), [single]650)
	$body.AddBezier([single]($cx - 150 * $s), [single]650, [single]($cx - 290 * $s), [single]700, [single]($cx - 320 * $s), [single]800, [single]($cx - 325 * $s), [single]$h)
	$body.AddLine([single]($cx - 325 * $s), [single]$h, [single]($cx + 325 * $s), [single]$h)
	$body.AddBezier([single]($cx + 325 * $s), [single]$h, [single]($cx + 320 * $s), [single]800, [single]($cx + 290 * $s), [single]700, [single]($cx + 150 * $s), [single]650)
	$body.AddBezier([single]($cx + 150 * $s), [single]650, [single]($cx + 80), [single]620, [single]($cx + 60), [single]580, [single]($cx + 62), [single]500)
	$body.CloseFigure()
	$rect = New-Object System.Drawing.RectangleF 0, 240, $w, ($h - 240)
	$brush = New-Object System.Drawing.Drawing2D.LinearGradientBrush $rect, ([System.Drawing.ColorTranslator]::FromHtml($top)), ([System.Drawing.ColorTranslator]::FromHtml($bottom)), 90.0
	# a soft rim, so the shape reads against a dark scene: stroked first, then filled over, so only the outer edge stays
	$pen = New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb(80, 236, 228, 210)), 5
	$g.DrawPath($pen, $p)
	$g.DrawPath($pen, $body)
	$g.FillPath($brush, $body)
	$g.FillPath($brush, $p)
	$g.Dispose()
	$bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
	$bmp.Dispose()
	Write-Host "wrote $path"
}

New-Bust (Join-Path $root "main-character\default.png") 1.0 "#4a4f58" "#1f2226"
New-Bust (Join-Path $root "lydia\default.png") 0.86 "#55504a" "#221f1c"
