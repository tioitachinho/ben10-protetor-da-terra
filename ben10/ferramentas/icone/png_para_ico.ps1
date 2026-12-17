# Converte uma imagem em .ico (16 a 256 px, quadros PNG) para o exe.
# -TirarFundo apaga o fundo claro ligado as bordas (ex.: xadrez "falso" de imagens da internet);
# o branco de dentro do desenho fica, se estiver cercado por contorno escuro.
#   powershell -File ferramentas\icone\png_para_ico.ps1 -Entrada "ben 10 icone.png" -Saida ps2xRuntime\res\icone.ico -TirarFundo
param([Parameter(Mandatory)][string]$Entrada, [Parameter(Mandatory)][string]$Saida, [switch]$TirarFundo, [string]$Previa = "")
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
$src = New-Object System.Drawing.Bitmap((Resolve-Path $Entrada).Path)
$w = $src.Width; $h = $src.Height
$img = New-Object System.Drawing.Bitmap($w, $h, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
$g = [System.Drawing.Graphics]::FromImage($img); $g.DrawImage($src, 0, 0, $w, $h); $g.Dispose(); $src.Dispose()

# Pixels para array (rapido)
$rect = New-Object System.Drawing.Rectangle(0, 0, $w, $h)
$data = $img.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadWrite, $img.PixelFormat)
$px = New-Object byte[] ($data.Stride * $h)
[System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $px, 0, $px.Length)
$stride = $data.Stride

if ($TirarFundo) {
    $fundo = New-Object bool[] ($w * $h)
    $fila = New-Object System.Collections.Generic.Queue[int]
    function Claro([int]$i) {
        $o = ($i % $w) * 4 + [math]::Floor($i / $w) * $stride
        $b = $px[$o]; $gg = $px[$o + 1]; $r = $px[$o + 2]; $a = $px[$o + 3]
        if ($a -lt 30) { return $true }
        $mx = [math]::Max($r, [math]::Max($gg, $b)); $mn = [math]::Min($r, [math]::Min($gg, $b))
        return ($mn -ge 175 -and ($mx - $mn) -le 25)   # branco/cinza claro sem cor
    }
    for ($x = 0; $x -lt $w; $x++) { $fila.Enqueue($x); $fila.Enqueue(($h - 1) * $w + $x) }
    for ($y = 0; $y -lt $h; $y++) { $fila.Enqueue($y * $w); $fila.Enqueue($y * $w + $w - 1) }
    while ($fila.Count -gt 0) {
        $i = $fila.Dequeue()
        if ($fundo[$i] -or -not (Claro $i)) { continue }
        $fundo[$i] = $true
        $x = $i % $w; $y = [math]::Floor($i / $w)
        if ($x -gt 0) { $fila.Enqueue($i - 1) }; if ($x -lt $w - 1) { $fila.Enqueue($i + 1) }
        if ($y -gt 0) { $fila.Enqueue($i - $w) }; if ($y -lt $h - 1) { $fila.Enqueue($i + $w) }
    }
    for ($i = 0; $i -lt $w * $h; $i++) {
        if ($fundo[$i]) { $o = ($i % $w) * 4 + [math]::Floor($i / $w) * $stride; $px[$o + 3] = 0 }
    }
}
# Caixa do desenho (alfa > 0)
$x0 = $w; $y0 = $h; $x1 = -1; $y1 = -1
for ($y = 0; $y -lt $h; $y++) { for ($x = 0; $x -lt $w; $x++) {
    if ($px[$x * 4 + $y * $stride + 3] -gt 0) { if ($x -lt $x0) { $x0 = $x }; if ($x -gt $x1) { $x1 = $x }; if ($y -lt $y0) { $y0 = $y }; if ($y -gt $y1) { $y1 = $y } }
} }
[System.Runtime.InteropServices.Marshal]::Copy($px, 0, $data.Scan0, $px.Length)
$img.UnlockBits($data)

# Quadrado com margem pequena, desenho centrado
$lado = [math]::Max($x1 - $x0 + 1, $y1 - $y0 + 1)
$lado = [int]($lado * 1.04)
$quad = New-Object System.Drawing.Bitmap($lado, $lado, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
$g = [System.Drawing.Graphics]::FromImage($quad)
$g.DrawImage($img, [int](($lado - ($x1 - $x0 + 1)) / 2), [int](($lado - ($y1 - $y0 + 1)) / 2),
    (New-Object System.Drawing.Rectangle($x0, $y0, ($x1 - $x0 + 1), ($y1 - $y0 + 1))), [System.Drawing.GraphicsUnit]::Pixel)
$g.Dispose()

$quadros = @()
foreach ($n in 16, 24, 32, 48, 64, 128, 256) {
    $bmp = New-Object System.Drawing.Bitmap($n, $n, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $g.CompositingMode = [System.Drawing.Drawing2D.CompositingMode]::SourceCopy
    $g.DrawImage($quad, 0, 0, $n, $n); $g.Dispose()
    $ms = New-Object System.IO.MemoryStream
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    if ($n -eq 256 -and $Previa) { $bmp.Save($Previa, [System.Drawing.Imaging.ImageFormat]::Png) }
    $quadros += , @($n, $ms.ToArray()); $bmp.Dispose()
}
# ICO: cabecalho + diretorio + PNGs
$out = New-Object System.IO.MemoryStream
$bw = New-Object System.IO.BinaryWriter($out)
$bw.Write([uint16]0); $bw.Write([uint16]1); $bw.Write([uint16]$quadros.Count)
$pos = 6 + 16 * $quadros.Count
foreach ($q in $quadros) {
    $n = $q[0] % 256
    $bw.Write([byte]$n); $bw.Write([byte]$n); $bw.Write([byte]0); $bw.Write([byte]0)
    $bw.Write([uint16]1); $bw.Write([uint16]32); $bw.Write([uint32]$q[1].Length); $bw.Write([uint32]$pos)
    $pos += $q[1].Length
}
foreach ($q in $quadros) { $bw.Write($q[1]) }
$bw.Flush()
[System.IO.File]::WriteAllBytes($Saida, $out.ToArray())
"$Saida ($($out.Length) bytes, $($quadros.Count) tamanhos; desenho ${x0},${y0}-${x1},${y1})"
