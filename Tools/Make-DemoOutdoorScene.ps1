# Assets/Scenes/demo_outdoor.scene を作る。歩きの VRM のシーン（test_animation_pose.scene）に、時刻（TimeOfDay。太陽を回す）と、
# キャラクターのクリップの切り替え（ClipKeyInput。Animator の付いた根のノード）を足したもの。
# 先に Tools/Make-AnimationPoseScene.ps1 で test_animation_pose.scene を作っておく。
# 使い方: pwsh -NoProfile -File Tools/Make-DemoOutdoorScene.ps1
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$text = [System.IO.File]::ReadAllText((Join-Path $root 'Tests/Scenes/test_animation_pose.scene'))
$text = $text -replace "`r`n", "`n"

# 太陽は GameObject &2、Animator は &5000。どちらも無ければ、元のシーンの形が変わったので止める。
if (-not $text.Contains("m_Name: `"Sun`"") -or -not $text.Contains("--- !u!114 &5000`n")) {
    throw 'test_animation_pose.scene に Sun か Animator（&5000）が無い'
}
$text = $text.Replace("  - component: {fileID: 5000}`n", "  - component: {fileID: 5000}`n  - component: {fileID: 5001}`n")
$animatorStart = $text.IndexOf("--- !u!114 &5000`n")
$animatorEnd = $text.IndexOf("`n---", $animatorStart) + 1
$animatorObject = [regex]::Match($text.Substring($animatorStart), 'm_GameObject: \{fileID: (\d+)\}').Groups[1].Value
$clipKey = "--- !u!114 &5001`nMonoBehaviour:`n  serializedVersion: 1`n  m_GameObject: {fileID: $animatorObject}`n  m_TypeName: `"ClipKeyInput`"`n"
$text = $text.Insert($animatorEnd, $clipKey)

if (-not $text.EndsWith("`n")) { $text += "`n" }
$text += "--- !u!1 &6000`nGameObject:`n  serializedVersion: 1`n  m_EntityGuid: c3000000000000000000000000006000`n  m_Name: `"Time Of Day`"`n  m_IsActive: 1`n  m_TagString: `"Untagged`"`n  m_Layer: 0`n  m_StaticEditorFlags: 0`n  m_Component:`n  - component: {fileID: 6001}`n  - component: {fileID: 6002}`n"
$text += "--- !u!4 &6001`nTransform:`n  serializedVersion: 1`n  m_GameObject: {fileID: 6000}`n  m_LocalPosition: {x: 0, y: 0, z: 0}`n  m_LocalRotation: {x: 0, y: 0, z: 0, w: 1}`n  m_LocalScale: {x: 1, y: 1, z: 1}`n  m_Children: []`n  m_Father: {fileID: 0}`n"
$text += "--- !u!114 &6002`nMonoBehaviour:`n  serializedVersion: 1`n  m_GameObject: {fileID: 6000}`n  m_TypeName: `"TimeOfDay`"`n  m_Time: 0`n  m_DayLength: 120`n  m_SunSource: {fileID: 2}`n  m_OrbitTilt: 35`n"

$dir = Join-Path $root 'Assets/Scenes'
[void](New-Item -ItemType Directory -Force -Path $dir)
[System.IO.File]::WriteAllText((Join-Path $dir 'demo_outdoor.scene'), $text, (New-Object System.Text.UTF8Encoding $false))
"demo_outdoor.scene: animator=$animatorObject"
