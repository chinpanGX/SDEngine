# Toon の透明の画像テスト用の VRM を作る（FR-TOON-03）。
# 1 つのメッシュに 4 つのプリミティブ（四角形）と 4 つの材質: OPAQUE、MASK、BLEND、BLEND + transparentWithZWrite。
# BLEND と BLEND+ZWrite は、それぞれ OPAQUE と MASK の四角形に一部が重なる（手前）。
# 出力: Tests/Data/Toon/toon_alpha.vrm と toon_alpha.vrm.meta（固定の GUID）。
# 使い方: pwsh -NoProfile -File Tools/Make-ToonTestVrm.ps1

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$outDir = Join-Path $root 'Tests/Data/Toon'
New-Item -ItemType Directory -Force $outDir | Out-Null

# 四角形: 左端の x、z（glTF は右手系。取り込みで Z が反転するので、大きいほどカメラに近い）、材質。幅と高さは 0.5。
$quads = @(
    @{ X = -0.8;  Z = -0.1; Name = 'Opaque' },
    @{ X = -0.65; Z = 0.0; Name = 'Blend' },
    @{ X = 0.2;   Z = -0.1; Name = 'Mask' },
    @{ X = 0.35;  Z = 0.0; Name = 'BlendZWrite' }
)
$materials = @(
    @{ name = 'Opaque'; alphaMode = 'OPAQUE'; color = @(1.0, 0.2, 0.2, 1.0); zwrite = $false },
    @{ name = 'Blend'; alphaMode = 'BLEND'; color = @(0.2, 0.2, 1.0, 0.5); zwrite = $false },
    @{ name = 'Mask'; alphaMode = 'MASK'; color = @(0.2, 1.0, 0.2, 0.8); zwrite = $false },
    @{ name = 'BlendZWrite'; alphaMode = 'BLEND'; color = @(1.0, 1.0, 0.2, 0.5); zwrite = $true }
)

$bin = New-Object System.IO.MemoryStream
$writer = New-Object System.IO.BinaryWriter($bin)
$positions = @(); $normals = @(); $uvs = @(); $indices = @()
foreach ($q in $quads) {
    $x0 = [single]$q.X; $x1 = [single]($q.X + 0.5); $z = [single]$q.Z
    $positions += , @($x0, 0.0, $z, $x1, 0.0, $z, $x1, 0.5, $z, $x0, 0.5, $z)
}
$posOffset = 0
foreach ($p in $positions) { foreach ($v in $p) { $writer.Write([single]$v) } }
$norOffset = [int]$bin.Position
for ($i = 0; $i -lt 16; ++$i) { $writer.Write([single]0); $writer.Write([single]0); $writer.Write([single]-1) }
$uvOffset = [int]$bin.Position
for ($i = 0; $i -lt 4; ++$i) { foreach ($v in 0, 1, 1, 1, 1, 0, 0, 0) { $writer.Write([single]$v) } }
$idxOffset = [int]$bin.Position
for ($i = 0; $i -lt 4; ++$i) { foreach ($v in 0, 1, 2, 0, 2, 3) { $writer.Write([uint16]$v) } }
# MASK 用のアルファ画像: 左に丸い穴（アルファ 0。背景が見える）、ほかは不透明（アルファ 255）。
Add-Type -AssemblyName System.Drawing
$bmp = New-Object System.Drawing.Bitmap(64, 64, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
for ($py = 0; $py -lt 64; ++$py) {
    for ($px = 0; $px -lt 64; ++$px) {
        $dx = ($px + 0.5) / 64 - 0.2; $dy = ($py + 0.5) / 64 - 0.5
        $a = if (($dx * $dx + $dy * $dy) -lt 0.17 * 0.17) { 0 } else { 255 }
        $bmp.SetPixel($px, $py, [System.Drawing.Color]::FromArgb($a, 255, 255, 255))
    }
}
$png = New-Object System.IO.MemoryStream
$bmp.Save($png, [System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()
while ($bin.Length % 4 -ne 0) { $writer.Write([byte]0) }
$pngOffset = [int]$bin.Position
$pngBytes = $png.ToArray()
$writer.Write($pngBytes)
while ($bin.Length % 4 -ne 0) { $writer.Write([byte]0) }
$writer.Flush()
$binBytes = $bin.ToArray()

$bufferViews = @(
    @{ buffer = 0; byteOffset = $posOffset; byteLength = 192 },
    @{ buffer = 0; byteOffset = $norOffset; byteLength = 192 },
    @{ buffer = 0; byteOffset = $uvOffset; byteLength = 128 },
    @{ buffer = 0; byteOffset = $idxOffset; byteLength = 48 },
    @{ buffer = 0; byteOffset = $pngOffset; byteLength = $pngBytes.Length }
)
$accessors = @()
$primitives = @()
for ($i = 0; $i -lt 4; ++$i) {
    $q = $quads[$i]
    $base = $accessors.Count
    $accessors += @{ bufferView = 0; byteOffset = $i * 48; componentType = 5126; count = 4; type = 'VEC3';
        min = @($q.X, 0.0, $q.Z); max = @(($q.X + 0.5), 0.5, $q.Z) }
    $accessors += @{ bufferView = 1; byteOffset = $i * 48; componentType = 5126; count = 4; type = 'VEC3' }
    $accessors += @{ bufferView = 2; byteOffset = $i * 32; componentType = 5126; count = 4; type = 'VEC2' }
    $accessors += @{ bufferView = 3; byteOffset = $i * 12; componentType = 5123; count = 6; type = 'SCALAR' }
    $primitives += @{ attributes = @{ POSITION = $base; NORMAL = $base + 1; TEXCOORD_0 = $base + 2 }
        indices = $base + 3; material = $i }
}
$gltfMaterials = @()
foreach ($m in $materials) {
    $mtoon = @{ specVersion = '1.0'; transparentWithZWrite = $m.zwrite; shadeColorFactor = @(0.4, 0.4, 0.4) }
    $gltfMaterials += @{ name = $m.name; alphaMode = $m.alphaMode; alphaCutoff = 0.5; doubleSided = $true
        pbrMetallicRoughness = $(
            $pbr = @{ baseColorFactor = $m.color }
            if ($m.name -eq 'Mask') { $pbr.baseColorTexture = @{ index = 0 } }
            $pbr)
        extensions = @{ VRMC_materials_mtoon = $mtoon } }
}
$gltf = @{
    asset = @{ version = '2.0' }
    scene = 0
    scenes = @(@{ nodes = @(0, 1) })
    nodes = @(@{ name = 'Hips' }, @{ name = 'ToonAlpha'; mesh = 0 })
    meshes = @(@{ name = 'ToonAlpha'; primitives = $primitives })
    materials = $gltfMaterials
    accessors = $accessors
    images = @(@{ bufferView = 4; mimeType = 'image/png' })
    textures = @(@{ source = 0 })
    bufferViews = $bufferViews
    buffers = @(@{ byteLength = $binBytes.Length })
    extensionsUsed = @('VRMC_vrm', 'VRMC_materials_mtoon')
    extensions = @{ VRMC_vrm = @{ specVersion = '1.0'; humanoid = @{ humanBones = @{ hips = @{ node = 0 } } } } }
}
$json = $gltf | ConvertTo-Json -Depth 20 -Compress
$jsonBytes = [System.Text.Encoding]::UTF8.GetBytes($json)
$jsonPad = (4 - ($jsonBytes.Length % 4)) % 4
$jsonBytes = [byte[]]($jsonBytes + (@([byte]0x20) * $jsonPad))

$glb = New-Object System.IO.MemoryStream
$gw = New-Object System.IO.BinaryWriter($glb)
$gw.Write([uint32]0x46546C67); $gw.Write([uint32]2)
$gw.Write([uint32](12 + 8 + $jsonBytes.Length + 8 + $binBytes.Length))
$gw.Write([uint32]$jsonBytes.Length); $gw.Write([uint32]0x4E4F534A); $gw.Write($jsonBytes)
$gw.Write([uint32]$binBytes.Length); $gw.Write([uint32]0x004E4942); $gw.Write([byte[]]$binBytes)
$gw.Flush()
[System.IO.File]::WriteAllBytes((Join-Path $outDir 'toon_alpha.vrm'), $glb.ToArray())

$meta = @"
fileFormatVersion: 2
guid: 5a1e7c0d3b6f4e2a8c9d1f0b2a3c4d5e
ModelImporter:
  subAssets:
  - type: Mesh
    name: ToonAlpha
    fileID: 4300000
  - type: Material
    name: Opaque
    fileID: 2100000
  - type: Material
    name: Blend
    fileID: 2100002
  - type: Material
    name: Mask
    fileID: 2100004
  - type: Material
    name: BlendZWrite
    fileID: 2100006

"@
[System.IO.File]::WriteAllText((Join-Path $outDir 'toon_alpha.vrm.meta'), ($meta -replace "`r`n", "`n").TrimEnd("`n") + "`n", (New-Object System.Text.UTF8Encoding($false)))
Write-Host "OK: $outDir"
