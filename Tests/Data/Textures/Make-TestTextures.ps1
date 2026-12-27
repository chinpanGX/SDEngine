# テストで使う既知の画素の画像を作る（D-TST-09）。実行: pwsh -NoProfile -File Tests/Data/Textures/Make-TestTextures.ps1
# 作るもの:
#   known_2x2.png         2x2。左上から赤、緑、青、白（不透明）
#   known_4x4_mips.dds    4x4、ミップ 3 段、R8G8B8A8_UNORM。画素の値は TextureImportTests.cpp と同じ式
# 同じ内容から同じバイト列ができる（圧縮の設定を固定している）。
$ErrorActionPreference = 'Stop'
$directory = $PSScriptRoot

function Get-Crc32([byte[]]$bytes) {
    $crc = [uint32]::MaxValue
    foreach ($byte in $bytes) {
        $crc = $crc -bxor $byte
        for ($bit = 0; $bit -lt 8; ++$bit) {
            if ($crc -band 1) { $crc = ($crc -shr 1) -bxor [uint32]3988292384 } else { $crc = $crc -shr 1 }
        }
    }
    return $crc -bxor [uint32]::MaxValue
}

function Get-BigEndian([uint32]$value) {
    $bytes = [BitConverter]::GetBytes($value)
    [Array]::Reverse($bytes)
    return , $bytes
}

function New-PngChunk([string]$type, [byte[]]$data) {
    $typeBytes = [Text.Encoding]::ASCII.GetBytes($type)
    $body = [byte[]]($typeBytes + $data)
    $chunk = [System.Collections.Generic.List[byte]]::new()
    $chunk.AddRange((Get-BigEndian ([uint32]$data.Length)))
    $chunk.AddRange($body)
    $chunk.AddRange((Get-BigEndian (Get-Crc32 $body)))
    return , $chunk.ToArray()
}

function Write-Png([string]$path, [int]$width, [int]$height, [byte[]]$rgba) {
    $raw = [System.Collections.Generic.List[byte]]::new()
    for ($y = 0; $y -lt $height; ++$y) {
        $raw.Add(0)  # フィルタなし
        $raw.AddRange([byte[]]$rgba[($y * $width * 4)..((($y + 1) * $width * 4) - 1)])
    }
    $memory = [System.IO.MemoryStream]::new()
    $zlib = [System.IO.Compression.ZLibStream]::new($memory, [System.IO.Compression.CompressionLevel]::NoCompression, $true)
    $zlib.Write($raw.ToArray(), 0, $raw.Count)
    $zlib.Dispose()
    $header = [System.Collections.Generic.List[byte]]::new()
    $header.AddRange((Get-BigEndian ([uint32]$width)))
    $header.AddRange((Get-BigEndian ([uint32]$height)))
    $header.AddRange([byte[]](8, 6, 0, 0, 0))  # 8 ビット、RGBA
    $file = [System.Collections.Generic.List[byte]]::new()
    $file.AddRange([byte[]](0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A))
    $file.AddRange((New-PngChunk 'IHDR' $header.ToArray()))
    $file.AddRange((New-PngChunk 'IDAT' $memory.ToArray()))
    $file.AddRange((New-PngChunk 'IEND' ([byte[]]@())))
    [System.IO.File]::WriteAllBytes($path, $file.ToArray())
}

function Get-DdsMipPixels([int]$mip) {
    switch ($mip) {
        0 { foreach ($y in 0..3) { foreach ($x in 0..3) { [byte]($x * 64); [byte]($y * 64); [byte]128; [byte]255 } } }
        1 { foreach ($y in 0..1) { foreach ($x in 0..1) { [byte]($x * 200); [byte]($y * 200); [byte]64; [byte]255 } } }
        2 { [byte]10; [byte]20; [byte]30; [byte]255 }
    }
}

function Write-Dds([string]$path) {
    $stream = [System.IO.MemoryStream]::new()
    $writer = [System.IO.BinaryWriter]::new($stream)
    $writer.Write([uint32]0x20534444)  # "DDS "
    $writer.Write([uint32]124)
    $writer.Write([uint32]0x0002100F)  # CAPS | HEIGHT | WIDTH | PITCH | PIXELFORMAT | MIPMAPCOUNT
    $writer.Write([uint32]4)           # height
    $writer.Write([uint32]4)           # width
    $writer.Write([uint32]16)          # pitch
    $writer.Write([uint32]0)           # depth
    $writer.Write([uint32]3)           # mip count
    1..11 | ForEach-Object { $writer.Write([uint32]0) }
    $writer.Write([uint32]32)          # DDS_PIXELFORMAT のサイズ
    $writer.Write([uint32]0x41)        # RGB | ALPHAPIXELS
    $writer.Write([uint32]0)
    $writer.Write([uint32]32)
    $writer.Write([uint32]0x000000FF)
    $writer.Write([uint32]0x0000FF00)
    $writer.Write([uint32]0x00FF0000)
    $writer.Write([uint32]4278190080)
    $writer.Write([uint32]0x401008)    # COMPLEX | MIPMAP | TEXTURE
    1..4 | ForEach-Object { $writer.Write([uint32]0) }
    foreach ($mip in 0..2) { $writer.Write([byte[]]@(Get-DdsMipPixels $mip)) }
    $writer.Flush()
    [System.IO.File]::WriteAllBytes($path, $stream.ToArray())
}

Write-Png (Join-Path $directory 'known_2x2.png') 2 2 ([byte[]](255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255))
Write-Dds (Join-Path $directory 'known_4x4_mips.dds')
# DebugView の Ambient Occlusion のテスト用。G が 204（0.8）の 1x1。Occlusion は線形で読むので 0.8 になる。
Write-Png (Join-Path $directory '../../../Samples/Demo/Assets/VisualTests/Data/Material/DebugView/occlusion_g204.png') 1 1 ([byte[]](0, 204, 0, 255))
# ビジュアルテストの Normal Map の項目用。64x64、縦横 8 周期の波の高さ sin(u) * sin(v) の法線（接線空間、緑は +Y）。
# 端でつながる。
$normalPixels = foreach ($y in 0..63) {
    foreach ($x in 0..63) {
        $u = 2 * [Math]::PI * 8 * ($x + 0.5) / 64
        $v = 2 * [Math]::PI * 8 * ($y + 0.5) / 64
        $nx = -[Math]::Cos($u) * [Math]::Sin($v)
        $ny = -[Math]::Sin($u) * [Math]::Cos($v)
        $length = [Math]::Sqrt($nx * $nx + $ny * $ny + 1)
        [byte][Math]::Round(($nx / $length * 0.5 + 0.5) * 255)
        [byte][Math]::Round(($ny / $length * 0.5 + 0.5) * 255)
        [byte][Math]::Round((1 / $length * 0.5 + 0.5) * 255)
        [byte]255
    }
}
Write-Png (Join-Path $directory '../../../Samples/Demo/Assets/VisualTests/Data/Material/Visual/pbr_normal_waves.png') 64 64 ([byte[]]$normalPixels)
# ゲーム内 UI の Image の項目用。どちらも 64x64、不透明。
# ui_quad は 32x32 の 4 色（左上から赤、緑、青、白）。上下と左右の取り違えが色で分かる。
$quadPixels = foreach ($y in 0..63) {
    foreach ($x in 0..63) {
        [byte]$(if (($x -lt 32) -eq ($y -lt 32)) { 255 } else { 0 })
        [byte]$(if ($x -ge 32) { 255 } else { 0 })
        [byte]$(if ($y -ge 32) { 255 } else { 0 })
        [byte]255
    }
}
Write-Png (Join-Path $directory '../../../Samples/Demo/Assets/VisualTests/Data/Material/Visual/ui_quad.png') 64 64 ([byte[]]$quadPixels)
# ui_frame は Sliced 用。境界は左 8、下 12、右 16、上 20。四隅が赤、辺が緑、中央が灰。
$framePixels = foreach ($y in 0..63) {
    foreach ($x in 0..63) {
        $side = ($x -lt 8) -or ($x -ge 48)
        $cap = ($y -lt 20) -or ($y -ge 52)
        if ($side -and $cap) { [byte]255; [byte]0; [byte]0 }
        elseif ($side -or $cap) { [byte]0; [byte]255; [byte]0 }
        else { [byte]64; [byte]64; [byte]64 }
        [byte]255
    }
}
Write-Png (Join-Path $directory '../../../Samples/Demo/Assets/VisualTests/Data/Material/Visual/ui_frame.png') 64 64 ([byte[]]$framePixels)
Write-Host 'known_2x2.png と known_4x4_mips.dds を作った'
