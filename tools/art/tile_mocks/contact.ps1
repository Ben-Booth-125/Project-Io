# A contact sheet of rendered mocks: contact.ps1 <folder> <out.jpg> <cols> <key> [<key> ...]
param($dir, $out, [int]$cols, [Parameter(ValueFromRemainingArguments)]$keys)
Add-Type -AssemblyName System.Drawing
$w = 640; $h = 400; $rows = [math]::Ceiling($keys.Count / $cols)
$o = New-Object Drawing.Bitmap ($w * $cols), ($h * $rows)
$g = [Drawing.Graphics]::FromImage($o); $g.InterpolationMode = 'HighQualityBicubic'
$f = New-Object Drawing.Font 'Segoe UI', 14
for ($i = 0; $i -lt $keys.Count; $i++) {
  $p = Join-Path $dir "$($keys[$i]).jpg"
  if (Test-Path $p) {
    $im = [Drawing.Image]::FromFile((Resolve-Path $p))
    $x = ($i % $cols) * $w; $y = [math]::Floor($i / $cols) * $h
    $g.DrawImage($im, $x, $y, $w - 4, $h - 4); $g.DrawString($keys[$i], $f, [Drawing.Brushes]::White, $x + 6, $y + 4); $im.Dispose()
  }
}
$o.Save($out, [Drawing.Imaging.ImageFormat]::Jpeg)
