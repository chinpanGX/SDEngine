# test_animation_pose.scene を、同梱 VRM のノードから作る（FR-ANIM-02）。Skinning 版の Make-SkinningPoseScene.ps1 から、姿勢の差分を除いて Animator を足したもの。
# 全ノードのエンティティ + VrmNodeReference、skin のあるノードに SkinnedMeshRenderer、根のノードに Animator（walk の .vrma）。
# 使い方: pwsh -NoProfile -File Tools/Make-AnimationPoseScene.ps1 [-Controller <.controller>] [-Out <.scene>]
# どちらのパスも、リポジトリの根からの相対。-Controller があれば、Animator は Clips を空にして、その Controller で動く。
param(
    [string]$Controller = '',
    [string]$Out = 'Tests/Scenes/test_animation_pose.scene'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$dir = Join-Path $root 'Samples/Demo/Assets/Characters/VRM1_Constraint_Twist_Sample'
$vrm = Join-Path $dir 'VRM1_Constraint_Twist_Sample.vrm'
$meta = Get-Content (Join-Path $dir 'VRM1_Constraint_Twist_Sample.vrm.meta') -Raw
$guid = [regex]::Match($meta, 'guid: (\w+)').Groups[1].Value
$subs = @(); $cur = $null
foreach ($line in ($meta -split "`n")) {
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

$bytes = [System.IO.File]::ReadAllBytes($vrm)
$jsonLen = [BitConverter]::ToInt32($bytes, 12)
$gltf = [System.Text.Encoding]::UTF8.GetString($bytes, 20, $jsonLen) | ConvertFrom-Json
$nodes = $gltf.nodes
$n = $nodes.Count
$parent = @(-1) * $n
for ($i = 0; $i -lt $n; $i++) { foreach ($c in @($nodes[$i].children)) { if ($null -ne $c) { $parent[$c] = $i } } }
$human = $gltf.extensions.VRMC_vrm.humanoid.humanBones

# hips の祖先をたどった根のノードに Animator を付ける。
$animRoot = [int]$human.hips.node
while ($parent[$animRoot] -ge 0) { $animRoot = $parent[$animRoot] }
$vrma = Get-Content (Join-Path $root 'Samples/Demo/Assets/Motions/Walk/walk_normal_002.vrma.meta') -Raw
$vrmaGuid = [regex]::Match($vrma, 'guid: (\w+)').Groups[1].Value

$animatorFields = "  m_Clips:`n  - {fileID: 0, guid: $vrmaGuid, type: 3}"
if ($Controller) {
    $controllerMeta = Join-Path $root "$Controller.meta"
    if (-not (Test-Path $controllerMeta)) { throw "$Controller.meta が無い" }
    $controllerGuid = [regex]::Match((Get-Content $controllerMeta -Raw), '(?m)^guid: (\w+)').Groups[1].Value
    if (-not $controllerGuid) { throw "$Controller.meta から GUID を読めない" }
    $animatorFields = "  m_Controller: {fileID: 9100000, guid: $controllerGuid, type: 2}`n  m_Clips: []"
}
$inv = [Globalization.CultureInfo]::InvariantCulture
function F($v) { ([double]$v).ToString('0.######', $inv) }
function Guid-Of($i) { 'c2000000000000000000000000' + ('{0:x6}' -f $i) }

$text = Get-Content (Join-Path $root 'Tests/Scenes/test_toon_full_body.scene') -Raw
$head = $text.Substring(0, $text.IndexOf("--- !u!1 &30`n"))
if ($Controller) {
    # 元のシーンのカメラは Untagged で、メインカメラにならない。Controller で動くシーンは、単体で開いて描くので、メインカメラにする。
    # 引数なしで作るシーンは、今の中身を変えないために、タグをそのままにする。
    $tagged = ([regex]'(m_Name: "Main Camera"\n(?:.*\n)*?\s*m_TagString: )"Untagged"').Replace($head, '$1"MainCamera"', 1)
    if ($tagged -eq $head) { throw 'Main Camera の m_TagString が見つからない' }
    $head = $tagged
}
$tailStart =$text.IndexOf("--- !u!1 &7`n")
$tail = $text.Substring($tailStart, $text.IndexOf("--- !u!1 &100003`n") - $tailStart)
$sb = New-Object System.Text.StringBuilder
[void]$sb.Append($head)
for ($i = 0; $i -lt $n; $i++) {
    $node = $nodes[$i]
    $name = if ($node.name) { $node.name } else { "Node$i" }
    $t = if ($node.translation) { $node.translation } else { @(0, 0, 0) }
    $r = if ($node.rotation) { @($node.rotation) } else { @(0, 0, 0, 1) }
    $s = if ($node.scale) { $node.scale } else { @(1, 1, 1) }
    $kids = @($node.children | Where-Object { $null -ne $_ })
    $go = 1000 + $i; $tr = 2000 + $i; $vr = 3000 + $i; $sk = 4000 + $i
    $comps = @($tr, $vr)
    if ($i -eq $animRoot) { $comps += 5000 }
    if ($null -ne $node.skin -and $null -ne $node.mesh) { $comps += $sk }
    [void]$sb.AppendLine("--- !u!1 &$go`nGameObject:`n  serializedVersion: 1`n  m_EntityGuid: $(Guid-Of $i)`n  m_Name: `"$($name -replace '"','')`"`n  m_IsActive: 1`n  m_TagString: `"Untagged`"`n  m_Layer: 0`n  m_StaticEditorFlags: 0`n  m_Component:")
    foreach ($c in $comps) { [void]$sb.AppendLine("  - component: {fileID: $c}") }
    $children = if ($kids.Count) { '[' + (($kids | ForEach-Object { "{fileID: $(2000 + $_)}" }) -join ', ') + ']' } else { '[]' }
    $father = if ($parent[$i] -ge 0) { 2000 + $parent[$i] } else { 0 }
    [void]$sb.AppendLine("--- !u!4 &$tr`nTransform:`n  serializedVersion: 1`n  m_GameObject: {fileID: $go}`n  m_LocalPosition: {x: $(F $t[0]), y: $(F $t[1]), z: $(F (-$t[2]))}`n  m_LocalRotation: {x: $(F (-$r[0])), y: $(F (-$r[1])), z: $(F $r[2]), w: $(F $r[3])}`n  m_LocalScale: {x: $(F $s[0]), y: $(F $s[1]), z: $(F $s[2])}`n  m_Children: $children`n  m_Father: {fileID: $father}")
    [void]$sb.AppendLine("--- !u!114 &$vr`nMonoBehaviour:`n  serializedVersion: 1`n  m_GameObject: {fileID: $go}`n  m_TypeName: `"VrmNodeReference`"`n  m_Vrm: {fileID: 0, guid: $guid, type: 3}`n  m_NodeIndex: $i")
    if ($i -eq $animRoot) {
        [void]$sb.AppendLine("--- !u!114 &5000`nMonoBehaviour:`n  serializedVersion: 1`n  m_GameObject: {fileID: $go}`n  m_TypeName: `"Animator`"`n  m_Enabled: 1`n$animatorFields`n  m_CurrentClip: 0`n  m_Speed: 1`n  m_Loop: 1")
    }
    if ($comps -contains $sk) {
        $mesh = $gltf.meshes[$node.mesh]
        $meshSub = Find-Sub 'Mesh' $mesh.name $node.mesh
        $mats = @()
        foreach ($p in $mesh.primitives) {
            $mi = [int]$p.material
            $ms = Find-Sub 'Material' $gltf.materials[$mi].name $mi
            $mats += "  - {fileID: $($ms.FileId), guid: $guid, type: 2}"
        }
        $bones = @($gltf.skins[$node.skin].joints | ForEach-Object { "  - {fileID: $(1000 + $_)}" })
        [void]$sb.AppendLine("--- !u!137 &$sk`nSkinnedMeshRenderer:`n  serializedVersion: 1`n  m_GameObject: {fileID: $go}`n  m_Enabled: 1`n  m_Mesh: {fileID: $($meshSub.FileId), guid: $guid, type: 3}`n  m_Materials:`n$($mats -join "`n")`n  m_Bones:`n$($bones -join "`n")`n  m_RootBone: {fileID: 0}")
    }
}
[void]$sb.Append($tail)
$sceneText = ($sb.ToString() -replace "`r`n", "`n")
[System.IO.File]::WriteAllText((Join-Path $root $Out), $sceneText, (New-Object System.Text.UTF8Encoding $false))
"nodes=$n"
