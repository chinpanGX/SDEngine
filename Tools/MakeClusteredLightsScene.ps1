# test_clustered_lights.scene を作る（FR-RND-03、D-TST-09）。
# 平面と箱を並べた場に、固定のシードで位置と色を決めた Point と Spot を合わせて 1024 灯置き、Premultiplied Alpha の
# 透明の板（Samples/Demo/Assets/VisualTests/Data/Material/ClusteredLights/clustered_glass.mat）を数枚重ねる。カメラは固定。
# 灯の位置と色の式は Tests/Runtime.Tests/RenderPipeline/ClusteredLightCullingTests.cpp の MakeLightsScene と同じ
# （同じ LCG、同じ乱数の使う順）。作ったファイルを Git に入れる。
param(
    [uint32]$Seed = 20261123,
    [int]$LightCount = 1024,
    [string]$Output = (Join-Path $PSScriptRoot '..\Tests\Scenes\test_clustered_lights.scene')
)
$ErrorActionPreference = 'Stop'

$script:State = [double]$Seed
function Next-Random {
    # 状態は 2^32 未満なので、積は 2^53 に収まり、double で正確に計算できる。
    $script:State = ($script:State * 1664525 + 1013904223) % 4294967296
    return [math]::Floor($script:State / 256) / 16777216.0
}
function F([double]$value) { return $value.ToString('0.######', [System.Globalization.CultureInfo]::InvariantCulture) }

$sb = [System.Text.StringBuilder]::new()
[void]$sb.Append("%YAML 1.1`n%TAG !u! tag:unity3d.com,2011:`n")
$script:Next = 1

function Add-Entity([string]$name, [double[]]$position, [double[]]$rotation, [double[]]$scale, [string[]]$components) {
    $id = $script:Next
    $script:Next++
    $guid = 'b1' + $id.ToString('x30')
    $transform = $id * 10 + 1
    $ids = @($transform)
    for ($k = 0; $k -lt $components.Count; $k++) { $ids += ($id * 10 + 2 + $k) }
    [void]$sb.Append("--- !u!1 &$id`nGameObject:`n  serializedVersion: 1`n  m_EntityGuid: $guid`n  m_Name: `"$name`"`n  m_IsActive: 1`n  m_TagString: `"Untagged`"`n  m_Layer: 0`n  m_StaticEditorFlags: 0`n  m_Component:`n")
    foreach ($c in $ids) { [void]$sb.Append("  - component: {fileID: $c}`n") }
    [void]$sb.Append("--- !u!4 &$transform`nTransform:`n  serializedVersion: 1`n  m_GameObject: {fileID: $id}`n")
    [void]$sb.Append("  m_LocalPosition: {x: $(F $position[0]), y: $(F $position[1]), z: $(F $position[2])}`n")
    [void]$sb.Append("  m_LocalRotation: {x: $(F $rotation[0]), y: $(F $rotation[1]), z: $(F $rotation[2]), w: $(F $rotation[3])}`n")
    [void]$sb.Append("  m_LocalScale: {x: $(F $scale[0]), y: $(F $scale[1]), z: $(F $scale[2])}`n  m_Children: []`n  m_Father: {fileID: 0}`n")
    for ($k = 0; $k -lt $components.Count; $k++) {
        $body = $components[$k].Replace('{GO}', "$id")
        [void]$sb.Append("--- !u!" + $body.Replace('{ID}', "$($ids[$k + 1])"))
    }
}

function Mesh-Components([int]$meshFileId, [string]$material) {
    return @(
        "33 &{ID}`nMeshFilter:`n  serializedVersion: 1`n  m_GameObject: {fileID: {GO}}`n  m_Mesh: {fileID: $meshFileId, guid: 5d3e0000000000000000000000000001, type: 0}`n",
        "23 &{ID}`nMeshRenderer:`n  serializedVersion: 1`n  m_GameObject: {fileID: {GO}}`n  m_Enabled: 1`n  m_Materials:`n  - $material`n"
    )
}
$defaultMaterial = '{fileID: 10303, guid: 5d3e0000000000000000000000000001, type: 0}'
$glassMaterial = '{fileID: 2100000, guid: 6a000000000000000000000000000c01, type: 2}'
$identity = @(0, 0, 0, 1)

# カメラ（固定。露出は光の強さに合わせる: f/2、1/15 s、ISO 100）。
$camera = "20 &{ID}`nCamera:`n  serializedVersion: 1`n  m_GameObject: {fileID: {GO}}`n  m_Enabled: 1`n  m_Projection: 0`n  m_FieldOfView: 60`n  m_NearClipPlane: 0.1`n  m_FarClipPlane: 100`n  m_VolumeMask: 4294967295`n  m_Aperture: 2`n  m_ShutterSpeed: 0.0666667`n  m_Iso: 100`n"
Add-Entity 'Main Camera' @(0, 3, -6) $identity @(1, 1, 1) @($camera)

# 場: 平面と箱。
Add-Entity 'Ground' @(0, 0, 30) $identity @(8, 1, 8) (Mesh-Components 10209 $defaultMaterial)
$boxes = @(@(-4, 1, 6), @(3, 1, 9), @(-1, 1.5, 14), @(6, 1, 18), @(-7, 1, 24), @(2, 2, 30))
$boxIndex = 0
foreach ($b in $boxes) {
    $boxIndex++
    Add-Entity "Box $boxIndex" $b $identity @(2, ($b[1] * 2), 2) (Mesh-Components 10202 $defaultMaterial)
}

# 透明の板（Cube を薄くしたもの）。奥から手前へ重ねる。
$glass = @(@(-2, 1.5, 8), @(1, 1.5, 6.5), @(0, 1.5, 12), @(-3, 1.5, 15))
$glassIndex = 0
foreach ($g in $glass) {
    $glassIndex++
    Add-Entity "Glass $glassIndex" $g $identity @(3, 2.5, 0.1) (Mesh-Components 10202 $glassMaterial)
}

# ライト（Point 3 灯に Spot 1 灯）。値の使う順は C++ のテストと同じ: x、y、z、r、g、b、range、spot_angle、yaw。
$intensity = 2000
for ($index = 0; $index -lt $LightCount; $index++) {
    $isSpot = ($index % 4) -eq 3
    $x = ((Next-Random) - 0.5) * 40.0
    $y = 0.5 + (Next-Random) * 2.0
    $z = 3.0 + (Next-Random) * 60.0
    $r = Next-Random
    $g = Next-Random
    $b = Next-Random
    $range = 1.5 + (Next-Random) * 1.5
    $spotAngle = 40.0 + (Next-Random) * 40.0
    $yaw = ((Next-Random) - 0.5) * 1.0
    # 向きは下向きに少し振る（C++ の to_light = (-yaw, 0.9, -0.3) の -1 倍が forward）。
    $dir = @($yaw, -0.9, 0.3)
    $len = [math]::Sqrt($dir[0] * $dir[0] + $dir[1] * $dir[1] + $dir[2] * $dir[2])
    $rotation = $identity
    if ($isSpot) {
        # +Z を $dir へ向ける回転（Z 軸と dir の外積の軸まわり）。
        $f = @(($dir[0] / $len), ($dir[1] / $len), ($dir[2] / $len))
        $axis = @((-$f[1]), $f[0], 0.0)
        $axisLength = [math]::Sqrt($axis[0] * $axis[0] + $axis[1] * $axis[1])
        $angle = [math]::Acos([math]::Max(-1.0, [math]::Min(1.0, $f[2])))
        $s = [math]::Sin($angle / 2) / $axisLength
        $rotation = @(($axis[0] * $s), ($axis[1] * $s), 0.0, [math]::Cos($angle / 2))
    }
    $type = if ($isSpot) { 0 } else { 2 }
    $name = if ($isSpot) { "Spot $index" } else { "Point $index" }
    $light = "108 &{ID}`nLight:`n  serializedVersion: 1`n  m_GameObject: {fileID: {GO}}`n  m_Enabled: 1`n  m_Type: $type`n  m_Range: $(F $range)`n"
    if ($isSpot) {
        $light += "  m_SpotAngle: $(F $spotAngle)`n  m_InnerSpotAngle: $(F ($spotAngle * 0.7))`n"
    }
    $light += "  m_Color: {r: $(F $r), g: $(F $g), b: $(F $b), a: 1}`n  m_Intensity: $intensity`n  m_ShadowType: 0`n"
    Add-Entity $name @($x, $y, $z) $rotation @(1, 1, 1) @($light)
}

$text = $sb.ToString()
if ([string]::IsNullOrEmpty($text)) { throw 'シーンの本文が空' }
[System.IO.File]::WriteAllText([System.IO.Path]::GetFullPath($Output), $text, [System.Text.UTF8Encoding]::new($false))
Write-Host "wrote $Output ($LightCount lights)"
