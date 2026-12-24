# 同梱の VRM の全ノードをボーンのエンティティにして、Skinned Mesh Renderer のシーンを作る（FR-TOON-05、D-TST-15）。
# test_toon_upper_body / test_toon_full_body は T ポーズのまま置き直し、test_skinning_pose は
# test_toon_full_body を元に、両腕を下ろし、片膝を曲げ、首を少し回したポーズを付ける。
# アウトライン違いの 6 シーン（FR-TOON-04）は、このスクリプトでは作らない。
# 使い方: pwsh -NoProfile -File Tools/Make-SkinningScenes.ps1
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$vrm = Join-Path $root 'Samples/Demo/Assets/Characters/VRM1_Constraint_Twist_Sample/VRM1_Constraint_Twist_Sample.vrm'
$bytes = [IO.File]::ReadAllBytes($vrm)
$gltf = [Text.Encoding]::UTF8.GetString($bytes, 20, [BitConverter]::ToUInt32($bytes, 12)) | ConvertFrom-Json
$inv = [Globalization.CultureInfo]::InvariantCulture
function F([double]$v) { return $v.ToString('R', $inv) }

# 回転 q = (x, y, z, w)。delta * rest（親の空間で足す）。
function Mul($a, $b) {
    return @(
        ($a[3] * $b[0] + $a[0] * $b[3] + $a[1] * $b[2] - $a[2] * $b[1]),
        ($a[3] * $b[1] - $a[0] * $b[2] + $a[1] * $b[3] + $a[2] * $b[0]),
        ($a[3] * $b[2] + $a[0] * $b[1] - $a[1] * $b[0] + $a[2] * $b[3]),
        ($a[3] * $b[3] - $a[0] * $b[0] - $a[1] * $b[1] - $a[2] * $b[2]))
}
function AxisAngle([string]$axis, [double]$degrees) {
    $h = $degrees * [Math]::PI / 360.0
    $s = [Math]::Sin($h)
    $v = @(0.0, 0.0, 0.0, [Math]::Cos($h))
    $v[@{ x = 0; y = 1; z = 2 }[$axis]] = $s
    return $v
}

# 取り込みと同じ Z の反転（GltfImporter.cpp）。
function NodeLocal($i) {
    $n = $gltf.nodes[$i]
    $t = if ($n.translation) { @($n.translation[0], $n.translation[1], - $n.translation[2]) } else { @(0.0, 0.0, 0.0) }
    $r = if ($n.rotation) { @(- $n.rotation[0], - $n.rotation[1], $n.rotation[2], $n.rotation[3]) } else { @(0.0, 0.0, 0.0, 1.0) }
    $s = if ($n.scale) { @($n.scale[0], $n.scale[1], $n.scale[2]) } else { @(1.0, 1.0, 1.0) }
    return @{ t = $t; r = $r; s = $s }
}

$meshCount = $gltf.meshes.Count            # ノード 0..meshCount-1 は Body、Face、Hair（メッシュのノード）。
$parent = @{}
for ($i = 0; $i -lt $gltf.nodes.Count; ++$i) {
    foreach ($c in @($gltf.nodes[$i].children)) { if ($null -ne $c) { $parent[[int]$c] = $i } }
}
$boneNodes = @($meshCount..($gltf.nodes.Count - 1))
function GoId($i) { return 100000 + $i }
function TfId($i) { return 200000 + $i }
function BoneGuid($i) { return 'c2000000000000000000000000' + ('{0:x6}' -f $i) }

# 腕は X の向きで下ろす向きが決まる（左は +X、右は -X）。肘は腕の軸まわりでなく Y まわりで前へ曲げる。
$human = $gltf.extensions.VRMC_vrm.humanoid.humanBones
$pose = @{
    ([int]$human.leftUpperArm.node)  = AxisAngle 'z' -70
    ([int]$human.rightUpperArm.node) = AxisAngle 'z' 70
    ([int]$human.leftLowerArm.node)  = AxisAngle 'y' 40
    ([int]$human.rightLowerArm.node) = AxisAngle 'y' -40
    ([int]$human.leftUpperLeg.node)  = AxisAngle 'x' 30
    ([int]$human.leftLowerLeg.node)  = AxisAngle 'x' -60
    ([int]$human.neck.node)          = AxisAngle 'y' 15
}

function BoneDocs([bool]$posed) {
    $sb = New-Object Text.StringBuilder
    foreach ($i in $boneNodes) {
        $name = $gltf.nodes[$i].name
        $local = NodeLocal $i
        if ($posed -and $pose.ContainsKey($i)) { $local.r = Mul $pose[$i] $local.r }
        $children = @($gltf.nodes[$i].children | Where-Object { $null -ne $_ })
        $father = if ($parent.ContainsKey($i) -and $parent[$i] -ge $meshCount) { TfId $parent[$i] } else { 0 }
        [void]$sb.Append("--- !u!1 &$(GoId $i)`nGameObject:`n  serializedVersion: 1`n  m_EntityGuid: $(BoneGuid $i)`n")
        [void]$sb.Append("  m_Name: `"$name`"`n  m_IsActive: 1`n  m_TagString: `"Untagged`"`n  m_Layer: 0`n  m_StaticEditorFlags: 0`n")
        [void]$sb.Append("  m_Component:`n  - component: {fileID: $(TfId $i)}`n")
        [void]$sb.Append("--- !u!4 &$(TfId $i)`nTransform:`n  serializedVersion: 1`n  m_GameObject: {fileID: $(GoId $i)}`n")
        [void]$sb.Append("  m_LocalPosition: {x: $(F $local.t[0]), y: $(F $local.t[1]), z: $(F $local.t[2])}`n")
        [void]$sb.Append("  m_LocalRotation: {x: $(F $local.r[0]), y: $(F $local.r[1]), z: $(F $local.r[2]), w: $(F $local.r[3])}`n")
        [void]$sb.Append("  m_LocalScale: {x: $(F $local.s[0]), y: $(F $local.s[1]), z: $(F $local.s[2])}`n")
        if ($children.Count -eq 0) { [void]$sb.Append("  m_Children: []`n") }
        else {
            [void]$sb.Append("  m_Children:`n")
            foreach ($c in $children) { [void]$sb.Append("  - {fileID: $(TfId $c)}`n") }
        }
        [void]$sb.Append("  m_Father: {fileID: $father}`n")
    }
    return $sb.ToString()
}

# MeshFilter と MeshRenderer の 2 つを、1 つの Skinned Mesh Renderer にする。
function ConvertScene([string]$source, [string]$target, [bool]$posed) {
    $text = [IO.File]::ReadAllText($source) -replace "`r`n", "`n"
    $docs = [regex]::Split($text, '(?m)^(?=--- )') | Where-Object { $_ -ne '' }
    $out = New-Object Text.StringBuilder
    $meshOf = @{}       # GameObject の fileID -> m_Mesh の行
    foreach ($d in $docs) {
        if ($d -match '(?m)^MeshFilter:' -and $d -match '(?m)^  m_GameObject: \{fileID: (\d+)\}' ) {
            $go = $Matches[1]
            [void]($d -match '(?m)^  m_Mesh: .*$'); $meshOf[$go] = $Matches[0]
        }
    }
    foreach ($d in $docs) {
        if ($d -match '(?m)^MeshFilter:') { continue }
        if ($d -match '(?m)^MeshRenderer:') {
            [void]($d -match '(?m)^  m_GameObject: \{fileID: (\d+)\}'); $go = $Matches[1]
            $mesh = [int](([regex]::Match($meshOf[$go], 'fileID: (\d+)')).Groups[1].Value)
            $skin = $gltf.skins[($mesh - 4300000) / 2]
            $d = $d -replace '(?m)^--- !u!23 ', '--- !u!137 ' -replace '(?m)^MeshRenderer:', 'SkinnedMeshRenderer:'
            $d = $d -replace '(?m)^  m_Materials:', ($meshOf[$go] + "`n  m_Materials:")
            $d = $d.TrimEnd("`n") + "`n  m_Bones:`n"
            foreach ($j in $skin.joints) { $d += "  - {fileID: $(GoId $j)}`n" }
            $d += "  m_RootBone: {fileID: $(GoId $skin.skeleton)}`n"
        }
        elseif ($d -match '(?m)^GameObject:') {
            # MeshFilter の component の行を消す。
            [void]($d -match '(?m)^--- !u!1 &(\d+)')
            $filterIds = @([regex]::Matches($text, '(?m)^--- !u!33 &(\d+)\nMeshFilter:\n  serializedVersion: 1\n  m_GameObject: \{fileID: ' + $Matches[1] + '\}') | ForEach-Object { $_.Groups[1].Value })
            foreach ($f in $filterIds) { $d = $d -replace "(?m)^  - component: \{fileID: $f\}\n", '' }
        }
        [void]$out.Append($d)
    }
    [void]$out.Append((BoneDocs $posed))
    [IO.File]::WriteAllText($target, $out.ToString().Replace("`r`n", "`n"), (New-Object Text.UTF8Encoding($false)))
}

$scenes = Join-Path $root 'Tests/Scenes'
$full = [IO.File]::ReadAllText((Join-Path $scenes 'test_toon_full_body.scene'))
if ($full -match 'SkinnedMeshRenderer') { throw 'test_toon_full_body.scene はすでに置き直し済み' }
ConvertScene (Join-Path $scenes 'test_toon_full_body.scene') (Join-Path $scenes 'test_skinning_pose.scene') $true
ConvertScene (Join-Path $scenes 'test_toon_upper_body.scene') (Join-Path $scenes 'test_toon_upper_body.scene') $false
ConvertScene (Join-Path $scenes 'test_toon_full_body.scene') (Join-Path $scenes 'test_toon_full_body.scene') $false
'done'
