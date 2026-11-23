# Toon のアウトラインの画像テスト用の派生のモデルを作る（FR-TOON-04）。
# 同梱の VRM（Assets/Characters/VRM1_Constraint_Twist_Sample）の GLB の JSON の outlineWidthMode だけを
# none / worldCoordinates / screenCoordinates に替えたコピーと、固定の GUID の .meta を Build/TestData/Toon/ に書く（Git に入れない）。
# -WriteScenes を付けると、test_toon_upper_body.scene（near）と test_toon_full_body.scene（far）の
# モデルの GUID を派生の GUID に替えた 6 つのシーン Tests/Scenes/test_toon_outline_<mode>_<near|far>.scene も書く。
# 使い方: pwsh -NoProfile -File Tools/Make-ToonOutlineVariants.ps1 [-WriteScenes]
param([switch]$WriteScenes)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$sourceDir = Join-Path $root 'Assets/Characters/VRM1_Constraint_Twist_Sample'
$sourceName = 'VRM1_Constraint_Twist_Sample'
$outDir = Join-Path $root 'Build/TestData/Toon'
New-Item -ItemType Directory -Force $outDir | Out-Null

$variants = @(
    @{ Key = 'none'; Mode = 'none'; Guid = '7a3c0f1e9b2d4a6c8e5f1d0b3c2a4e01' },
    @{ Key = 'world'; Mode = 'worldCoordinates'; Guid = '7a3c0f1e9b2d4a6c8e5f1d0b3c2a4e02' },
    @{ Key = 'screen'; Mode = 'screenCoordinates'; Guid = '7a3c0f1e9b2d4a6c8e5f1d0b3c2a4e03' }
)

$meta = [IO.File]::ReadAllText((Join-Path $sourceDir "$sourceName.vrm.meta"))
$sourceGuid = [regex]::Match($meta, '(?m)^guid: ([0-9a-f]{32})').Groups[1].Value
if (-not $sourceGuid) { throw '元の .vrm.meta に guid が無い' }

$bytes = [IO.File]::ReadAllBytes((Join-Path $sourceDir "$sourceName.vrm"))
$jsonLength = [int][BitConverter]::ToUInt32($bytes, 12)
if ([BitConverter]::ToUInt32($bytes, 16) -ne 0x4E4F534A) { throw '最初のチャンクが JSON ではない' }
$json = [Text.Encoding]::UTF8.GetString($bytes, 20, $jsonLength)
$tail = $bytes[(20 + $jsonLength)..($bytes.Length - 1)]

foreach ($v in $variants) {
    $newJson = [regex]::Replace($json, '"outlineWidthMode"\s*:\s*"[^"]*"', '"outlineWidthMode":"' + $v.Mode + '"')
    $jsonBytes = [Text.Encoding]::UTF8.GetBytes($newJson)
    $pad = (4 - ($jsonBytes.Length % 4)) % 4
    $jsonBytes = [byte[]]($jsonBytes + (@([byte]0x20) * $pad))
    $out = New-Object IO.MemoryStream
    $w = New-Object IO.BinaryWriter($out)
    $w.Write([uint32]0x46546C67); $w.Write([uint32]2)
    $w.Write([uint32](12 + 8 + $jsonBytes.Length + $tail.Length))
    $w.Write([uint32]$jsonBytes.Length); $w.Write([uint32]0x4E4F534A); $w.Write([byte[]]$jsonBytes)
    $w.Write([byte[]]$tail)
    $w.Flush()
    $name = "${sourceName}_outline_$($v.Key).vrm"
    [IO.File]::WriteAllBytes((Join-Path $outDir $name), $out.ToArray())
    [IO.File]::WriteAllText((Join-Path $outDir "$name.meta"), $meta.Replace($sourceGuid, $v.Guid), [Text.UTF8Encoding]::new($false))
}
Write-Host "派生のモデルを書いた: $outDir"

if ($WriteScenes) {
    foreach ($distance in @(@{ Key = 'near'; Source = 'test_toon_upper_body.scene' }, @{ Key = 'far'; Source = 'test_toon_full_body.scene' })) {
        $text = [IO.File]::ReadAllText((Join-Path $root "Tests/Scenes/$($distance.Source)"))
        if (-not $text.Contains($sourceGuid)) { throw "$($distance.Source) にモデルの GUID が無い" }
        foreach ($v in $variants) {
            $path = Join-Path $root "Tests/Scenes/test_toon_outline_$($v.Key)_$($distance.Key).scene"
            [IO.File]::WriteAllText($path, $text.Replace($sourceGuid, $v.Guid), [Text.UTF8Encoding]::new($false))
        }
    }
    Write-Host '6 つのシーンを書いた'
}
