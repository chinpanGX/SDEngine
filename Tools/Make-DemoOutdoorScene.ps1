# Assets/Scenes/demo_outdoor.scene と、そのシーンが使う材質、Volume Profile、.meta を作る（FR-DEMO-01）。
# 原点に VRM のキャラクター（Animator に待機と歩き、ClipKeyInput）、地面、まわりに KayKit の森の小物（半径 4〜15 m）と
# 建物（半径 25〜50 m、6 倍）、Directional Light と Time Of Day、Global Volume（空と自動露出）、OrbitCamera の付いたカメラ。
# 南（-Z）の ±45° には何も置かない（太陽の通り道の空を見せるため。43_資材 §3.2）。配置は固定のシードで毎回同じになる。
# 使う .gltf の .meta の subAssets を、glTF の JSON から埋める（guid は変えない）。
# 使い方: pwsh -NoProfile -File Tools/Make-DemoOutdoorScene.ps1
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$utf8 = New-Object System.Text.UTF8Encoding $false
function Write-Lf($path, $text) { [System.IO.File]::WriteAllText($path, ($text -replace "`r`n", "`n"), $utf8) }
$inv = [Globalization.CultureInfo]::InvariantCulture
function F($v) { ([double]$v).ToString('0.######', $inv) }
# GameObject の fileID は GUID の下位 64 bit になるので、区別する印（d1、d2、d3）を下位 64 bit にも入れる。
function Guid-Of($prefix, $i) { $prefix + ('{0:x8}' -f $i) }
function Meta-Guid($path) { [regex]::Match([System.IO.File]::ReadAllText($path), 'guid: (\w+)').Groups[1].Value }

$sceneDir = Join-Path $root 'Assets/Scenes'
[void](New-Item -ItemType Directory -Force -Path $sceneDir)
$sb = New-Object System.Text.StringBuilder
[void]$sb.Append("%YAML 1.1`n%TAG !u! tag:unity3d.com,2011:`n")
function Add-GameObject($go, $guid, $name, $comps) {
    [void]$sb.Append("--- !u!1 &$go`nGameObject:`n  serializedVersion: 1`n  m_EntityGuid: $guid`n  m_Name: `"$name`"`n  m_IsActive: 1`n  m_TagString: `"Untagged`"`n  m_Layer: 0`n  m_StaticEditorFlags: 0`n  m_Component:`n")
    foreach ($c in $comps) { [void]$sb.Append("  - component: {fileID: $c}`n") }
}
function Add-Transform($tr, $go, $pos, $rot, $scale, $children, $father) {
    [void]$sb.Append("--- !u!4 &$tr`nTransform:`n  serializedVersion: 1`n  m_GameObject: {fileID: $go}`n  m_LocalPosition: {x: $(F $pos[0]), y: $(F $pos[1]), z: $(F $pos[2])}`n  m_LocalRotation: {x: $(F $rot[0]), y: $(F $rot[1]), z: $(F $rot[2]), w: $(F $rot[3])}`n  m_LocalScale: {x: $(F $scale[0]), y: $(F $scale[1]), z: $(F $scale[2])}`n  m_Children: $children`n  m_Father: {fileID: $father}`n")
}
$identity = @(0, 0, 0, 1); $one = @(1, 1, 1); $zero = @(0, 0, 0)

# --- キャラクター（Make-AnimationPoseScene.ps1 と同じ、VRM のノードごとのエンティティ）
$charDir = Join-Path $root 'Assets/Characters/VRM1_Constraint_Twist_Sample'
$vrmPath = Join-Path $charDir 'VRM1_Constraint_Twist_Sample.vrm'
$vrmMeta = [System.IO.File]::ReadAllText("$vrmPath.meta")
$vrmGuid = [regex]::Match($vrmMeta, 'guid: (\w+)').Groups[1].Value
$subs = @(); $cur = $null
foreach ($line in ($vrmMeta -split "`n")) {
    if ($line -match '^\s+- type: (\w+)') { $cur = @{ Type = $Matches[1] }; $subs += $cur }
    elseif ($line -match '^\s+name: (.*)$' -and $cur) { $cur.Name = $Matches[1].Trim() }
    elseif ($line -match '^\s+fileID: (\d+)' -and $cur) { $cur.FileId = $Matches[1] }
}
function Find-Sub($type, $name, $index) {
    $same = @($subs | Where-Object { $_.Type -eq $type })
    $hit = $same | Where-Object { $_.Name -eq $name } | Select-Object -First 1
    if ($hit) { return $hit }
    return $same[$index]
}
$bytes = [System.IO.File]::ReadAllBytes($vrmPath)
$vrm = [System.Text.Encoding]::UTF8.GetString($bytes, 20, [BitConverter]::ToInt32($bytes, 12)) | ConvertFrom-Json
$nodes = $vrm.nodes; $n = $nodes.Count
$parent = @(-1) * $n
for ($i = 0; $i -lt $n; $i++) { foreach ($c in @($nodes[$i].children)) { if ($null -ne $c) { $parent[$c] = $i } } }
$animRoot = [int]$vrm.extensions.VRMC_vrm.humanoid.humanBones.hips.node
while ($parent[$animRoot] -ge 0) { $animRoot = $parent[$animRoot] }
$clipPaths = @('idle_loop.vrma', 'walk_normal_002.vrma') | ForEach-Object {
    $hit = Get-ChildItem (Join-Path $root 'Assets/Motions') -Recurse -Filter "$_.meta" | Select-Object -First 1
    if (-not $hit) { throw "Assets/Motions に $_ が無い" }
    "  - {fileID: 0, guid: $(Meta-Guid $hit.FullName), type: 3}"
}
$charGo = 1000 + $animRoot
for ($i = 0; $i -lt $n; $i++) {
    $node = $nodes[$i]
    $name = if ($i -eq $animRoot) { 'Character' } elseif ($node.name) { $node.name -replace '"', '' } else { "Node$i" }
    $t = if ($node.translation) { $node.translation } else { $zero }
    $r = if ($node.rotation) { @($node.rotation) } else { $identity }
    $s = if ($node.scale) { $node.scale } else { $one }
    $kids = @($node.children | Where-Object { $null -ne $_ })
    $go = 1000 + $i; $tr = 2000 + $i; $vr = 3000 + $i; $sk = 4000 + $i
    $comps = @($tr, $vr)
    if ($i -eq $animRoot) { $comps += 5000, 5001 }
    if ($null -ne $node.skin -and $null -ne $node.mesh) { $comps += $sk }
    Add-GameObject $go (Guid-Of 'd100000000000000d1000000' $i) $name $comps
    $children = if ($kids.Count) { '[' + (($kids | ForEach-Object { "{fileID: $(2000 + $_)}" }) -join ', ') + ']' } else { '[]' }
    $father = if ($parent[$i] -ge 0) { 2000 + $parent[$i] } else { 0 }
    # glTF（右手系）からの変換: z を反転し、回転の x と y を反転する。
    Add-Transform $tr $go @($t[0], $t[1], (-$t[2])) @((-$r[0]), (-$r[1]), $r[2], $r[3]) $s $children $father
    [void]$sb.Append("--- !u!114 &$vr`nMonoBehaviour:`n  serializedVersion: 1`n  m_GameObject: {fileID: $go}`n  m_TypeName: `"VrmNodeReference`"`n  m_Vrm: {fileID: 0, guid: $vrmGuid, type: 3}`n  m_NodeIndex: $i`n")
    if ($i -eq $animRoot) {
        [void]$sb.Append("--- !u!114 &5000`nMonoBehaviour:`n  serializedVersion: 1`n  m_GameObject: {fileID: $go}`n  m_TypeName: `"Animator`"`n  m_Enabled: 1`n  m_Clips:`n$($clipPaths -join "`n")`n  m_CurrentClip: 0`n  m_Speed: 1`n  m_Loop: 1`n")
        [void]$sb.Append("--- !u!114 &5001`nMonoBehaviour:`n  serializedVersion: 1`n  m_GameObject: {fileID: $go}`n  m_TypeName: `"ClipKeyInput`"`n")
    }
    if ($comps -contains $sk) {
        $mesh = $vrm.meshes[$node.mesh]
        $meshSub = Find-Sub 'Mesh' $mesh.name $node.mesh
        $mats = foreach ($p in $mesh.primitives) { $mi = [int]$p.material; "  - {fileID: $((Find-Sub 'Material' $vrm.materials[$mi].name $mi).FileId), guid: $vrmGuid, type: 2}" }
        $bones = @($vrm.skins[$node.skin].joints | ForEach-Object { "  - {fileID: $(1000 + $_)}" })
        [void]$sb.Append("--- !u!137 &$sk`nSkinnedMeshRenderer:`n  serializedVersion: 1`n  m_GameObject: {fileID: $go}`n  m_Enabled: 1`n  m_Mesh: {fileID: $($meshSub.FileId), guid: $vrmGuid, type: 3}`n  m_Materials:`n$($mats -join "`n")`n  m_Bones:`n$($bones -join "`n")`n  m_RootBone: {fileID: 0}`n")
    }
}
# キャラクターの高さ: 全メッシュの POSITION の y の最大（バインドポーズ）。
$charHeight = ($vrm.meshes | ForEach-Object { $_.primitives } | ForEach-Object { $vrm.accessors[$_.attributes.POSITION].max[1] } | Measure-Object -Maximum).Maximum

# --- カメラ、光、時刻、Volume、地面
Add-GameObject 1 'd200000000000000d200000000000001' 'Main Camera' @(11, 12, 13)
Add-Transform 11 1 @(0, 1.6, -5) @(-0.0871557, 0, 0, 0.9961947) $one '[]' 0
[void]$sb.Append("--- !u!20 &12`nCamera:`n  serializedVersion: 1`n  m_GameObject: {fileID: 1}`n  m_Enabled: 1`n  m_Projection: 0`n  m_FieldOfView: 60`n  m_NearClipPlane: 0.1`n  m_FarClipPlane: 1000`n  m_VolumeMask: 4294967295`n  m_Aperture: 16`n  m_ShutterSpeed: 0.005`n  m_Iso: 200`n")
[void]$sb.Append("--- !u!114 &13`nMonoBehaviour:`n  serializedVersion: 1`n  m_GameObject: {fileID: 1}`n  m_TypeName: `"OrbitCamera`"`n  m_Target: {fileID: $charGo}`n")
Add-GameObject 3 'd200000000000000d200000000000003' 'Directional Light' @(31, 32)
Add-Transform 31 3 @(0, 3, 0) @(0, 0.8870108, 0.4617486, 0) $one '[]' 0
[void]$sb.Append("--- !u!108 &32`nLight:`n  serializedVersion: 1`n  m_GameObject: {fileID: 3}`n  m_Enabled: 1`n  m_Type: 1`n  m_Color: {r: 1, g: 1, b: 1, a: 1}`n  m_Intensity: 20000`n  m_ShadowType: 1`n")
Add-GameObject 5 'd200000000000000d200000000000005' 'Time Of Day' @(51, 52)
Add-Transform 51 5 $zero $identity $one '[]' 0
[void]$sb.Append("--- !u!114 &52`nMonoBehaviour:`n  serializedVersion: 1`n  m_GameObject: {fileID: 5}`n  m_TypeName: `"TimeOfDay`"`n  m_Time: 0`n  m_DayLength: 120`n  m_SunSource: {fileID: 3}`n  m_OrbitTilt: 35`n")
Add-GameObject 9 'd200000000000000d200000000000009' 'Global Volume' @(91, 92)
Add-Transform 91 9 $zero $identity $one '[]' 0
[void]$sb.Append("--- !u!114 &92`nMonoBehaviour:`n  serializedVersion: 1`n  m_GameObject: {fileID: 9}`n  m_TypeName: `"Volume`"`n  m_Enabled: 1`n  m_Mode: 0`n  m_Shape: 0`n  m_BlendDistance: 0`n  m_Weight: 1`n  m_Priority: 0`n  m_Profile: `"Assets/Scenes/demo_outdoor.volumeprofile`"`n  m_Center: {x: 0, y: 0, z: 0}`n  m_Size: {x: 1, y: 1, z: 1}`n  m_Radius: 0.5`n")
$groundGuid = 'de000000000000000000000000000003'
Add-GameObject 2 'd200000000000000d200000000000002' 'Ground' @(21, 22, 23)
Add-Transform 21 2 $zero $identity @(100, 1, 100) '[]' 0
[void]$sb.Append("--- !u!33 &22`nMeshFilter:`n  serializedVersion: 1`n  m_GameObject: {fileID: 2}`n  m_Mesh: {fileID: 10209, guid: 5d3e0000000000000000000000000001, type: 0}`n")
[void]$sb.Append("--- !u!23 &23`nMeshRenderer:`n  serializedVersion: 1`n  m_GameObject: {fileID: 2}`n  m_Enabled: 1`n  m_Materials:`n  - {fileID: 2100000, guid: $groundGuid, type: 2}`n")

# --- 小物と建物。南（-Z）の ±45° を空ける: 角度は +Z から測り、-135°〜135° だけを使う。
$rng = New-Object System.Random 20261129
$forest = Join-Path $root 'Assets/Environment/KayKit/Forest'
$city = Join-Path $root 'Assets/Environment/KayKit/CityBuilderBits'
$forestPool = @(Get-ChildItem $forest -Filter *.gltf | Where-Object { $_.Name -match '^(Tree|Rock|Bush|Grass)_\w+_Color1\.gltf$' } | Sort-Object Name)
$models = @{}
function Get-Model($file) {
    if (-not $models.ContainsKey($file.FullName)) {
        $g = [System.IO.File]::ReadAllText($file.FullName) | ConvertFrom-Json
        $guid = Meta-Guid "$($file.FullName).meta"
        $lines = @("fileFormatVersion: 2", "guid: $guid", "ModelImporter:", "  subAssets:")
        for ($m = 0; $m -lt @($g.meshes).Count; $m++) { $lines += "  - type: Mesh", "    name: `"$(if ($g.meshes[$m].name) { $g.meshes[$m].name } else { "Mesh$m" })`"", "    fileID: $(4300000 + 2 * $m)" }
        for ($m = 0; $m -lt @($g.materials).Count; $m++) { $lines += "  - type: Material", "    name: `"$(if ($g.materials[$m].name) { $g.materials[$m].name } else { "Material$m" })`"", "    fileID: $(2100000 + 2 * $m)" }
        Write-Lf "$($file.FullName).meta" (($lines -join "`n") + "`n")
        $prims = @($g.meshes[0].primitives)
        $height = ($prims | ForEach-Object { $g.accessors[$_.attributes.POSITION].max[1] } | Measure-Object -Maximum).Maximum
        $models[$file.FullName] = @{ Guid = $guid; Materials = @($prims | ForEach-Object { [int]$_.material }); Height = $height; Meshes = @($g.meshes).Count }
    }
    return $models[$file.FullName]
}
$placed = 0
function Add-Prop($file, $radiusMin, $radiusMax, $scale) {
    $model = Get-Model $file
    $angle = ($rng.NextDouble() * 270 - 135) * [Math]::PI / 180
    $radius = $radiusMin + $rng.NextDouble() * ($radiusMax - $radiusMin)
    $yaw = $rng.NextDouble() * 2 * [Math]::PI
    $k = $script:placed; $script:placed++
    $go = 10000 + 4 * $k
    Add-GameObject $go (Guid-Of 'd300000000000000d3000000' $k) ($file.BaseName) @(($go + 1), ($go + 2), ($go + 3))
    Add-Transform ($go + 1) $go @(($radius * [Math]::Sin($angle)), 0, ($radius * [Math]::Cos($angle))) @(0, [Math]::Sin($yaw / 2), 0, [Math]::Cos($yaw / 2)) @($scale, $scale, $scale) '[]' 0
    # shortcut: glTF の最初のメッシュだけを置き、ノードの変換は使わない。複数メッシュの小物を使うときは、ノードごとに子を作る。
    [void]$sb.Append("--- !u!33 &$($go + 2)`nMeshFilter:`n  serializedVersion: 1`n  m_GameObject: {fileID: $go}`n  m_Mesh: {fileID: 4300000, guid: $($model.Guid), type: 3}`n")
    $mats = $model.Materials | ForEach-Object { "  - {fileID: $(2100000 + 2 * $_), guid: $($model.Guid), type: 2}" }
    [void]$sb.Append("--- !u!23 &$($go + 3)`nMeshRenderer:`n  serializedVersion: 1`n  m_GameObject: {fileID: $go}`n  m_Enabled: 1`n  m_Materials:`n$($mats -join "`n")`n")
}
for ($i = 0; $i -lt 40; $i++) { Add-Prop $forestPool[$rng.Next($forestPool.Count)] 4 15 1 }
foreach ($b in 'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H') { Add-Prop (Get-Item (Join-Path $city "building_$b.gltf")) 25 50 6 }

Write-Lf (Join-Path $sceneDir 'demo_outdoor.scene') $sb.ToString()
Write-Lf (Join-Path $sceneDir 'demo_outdoor.scene.meta') "fileFormatVersion: 2`nguid: de000000000000000000000000000001`nDefaultImporter:`n  userData: `"`"`n"
# 自動露出の暗所から明所の速さは 30。60 秒で 1 日を回す日の出でも、露出が遅れて明るくなりすぎないようにする。
Write-Lf (Join-Path $sceneDir 'demo_outdoor.volumeprofile') "%YAML 1.1`n%TAG !u! tag:unity3d.com,2011:`n--- !u!114 &11400000`nMonoBehaviour:`n  serializedVersion: 1`n  m_TypeName: `"VolumeProfile`"`n  components:`n  - {fileID: 1000001}`n  - {fileID: 1000002}`n--- !u!114 &1000001`nMonoBehaviour:`n  serializedVersion: 1`n  m_TypeName: `"PhysicallyBasedSky`"`n  m_Active: 1`n--- !u!114 &1000002`nMonoBehaviour:`n  serializedVersion: 1`n  m_TypeName: `"Exposure`"`n  m_Active: 1`n  m_Mode:`n    m_OverrideState: 1`n    m_Value: 1`n  m_AdaptationSpeedDarkToLight:`n    m_OverrideState: 1`n    m_Value: 30`n"
Write-Lf (Join-Path $sceneDir 'demo_outdoor.volumeprofile.meta') "fileFormatVersion: 2`nguid: de000000000000000000000000000002`nNativeFormatImporter:`n  mainObjectFileID: 11400000`n"
Write-Lf (Join-Path $sceneDir 'demo_outdoor_ground.mat') "%YAML 1.1`n%TAG !u! tag:unity3d.com,2011:`n--- !u!21 &2100000`nMaterial:`n  serializedVersion: 8`n  m_ObjectHideFlags: 0`n  m_Name: demo_outdoor_ground`n  m_Shader: {fileID: 4800000, guid: 5d3e0000000000000000000000000001, type: 0}`n  m_ShaderKeywords: `n  m_SavedProperties:`n    serializedVersion: 3`n    m_TexEnvs: []`n    m_Floats:`n    - _Metallic: 0`n    - _Smoothness: 0.2`n    - _Surface: 0`n    m_Colors:`n    - _BaseColor: {r: 0.25, g: 0.45, b: 0.15, a: 1}`n"
Write-Lf (Join-Path $sceneDir 'demo_outdoor_ground.mat.meta') "fileFormatVersion: 2`nguid: $groundGuid`nNativeFormatImporter:`n  mainObjectFileID: 2100000`n"

# 高さの比の記録（キャラクター、小物の種類ごとの高さ × 倍率）。
"character height=$(F $charHeight) m, props=$placed"
$models.GetEnumerator() | Sort-Object Key | ForEach-Object {
    $scale = if ($_.Key -like '*building_*') { 6 } else { 1 }
    "$([IO.Path]::GetFileNameWithoutExtension($_.Key)): height=$(F ($_.Value.Height * $scale)) m meshes=$($_.Value.Meshes)"
}
