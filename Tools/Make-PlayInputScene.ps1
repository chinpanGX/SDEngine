# test_play_input.scene を、test_animation_pose.scene から作る（再生中のキー入力でクリップを替える UI 自動化のシーン）。
# Animator の付いた根のエンティティの名前を Character にし、クリップをアイドルと歩行の 2 つにして、ClipKeyInput を足す。
# 使い方: pwsh -NoProfile -File Tools/Make-PlayInputScene.ps1（先に Make-AnimationPoseScene.ps1 を実行しておく）
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
function Get-MetaGuid($path) { [regex]::Match((Get-Content (Join-Path $root $path) -Raw), 'guid: (\w+)').Groups[1].Value }
$idle = Get-MetaGuid 'Samples/Demo/Assets/Motions/Idle/idle_loop.vrma.meta'
$walk = Get-MetaGuid 'Samples/Demo/Assets/Motions/Walk/walk_normal_002.vrma.meta'

$text = (Get-Content (Join-Path $root 'Tests/Scenes/test_animation_pose.scene') -Raw) -replace "`r`n", "`n"
# Animator（fileID 5000）を持つエンティティの名前と、コンポーネントの並び。
$owner = '(?s)(m_Name: )"[^"]*"((?:(?!--- ).)*?  - component: \{fileID: 5000\}\n)'
$clips = '(?s)(--- !u!114 &5000\n.*?  m_Clips:\n)(?:  - \{[^}]*\}\n)+(.*?  m_Loop: 1\n)'
foreach ($pattern in @($owner, $clips)) {
    if (([regex]::Matches($text, $pattern)).Count -ne 1) { throw "元のシーンの形が変わった: $pattern" }
}
$text = [regex]::Replace($text, $owner, "`$1`"Character`"`$2  - component: {fileID: 5001}`n")
$keyInput = "--- !u!114 &5001`nMonoBehaviour:`n  serializedVersion: 1`n  m_GameObject: {fileID: `$owner}`n  m_TypeName: `"ClipKeyInput`"`n"
$ownerId = [regex]::Match($text, '(?s)--- !u!114 &5000\n.*?m_GameObject: \{fileID: (-?\d+)\}').Groups[1].Value
$text = [regex]::Replace($text, $clips,
    "`$1  - {fileID: 0, guid: $idle, type: 3}`n  - {fileID: 0, guid: $walk, type: 3}`n`$2" + $keyInput.Replace('$owner', $ownerId))
[System.IO.File]::WriteAllText((Join-Path $root 'Tests/Scenes/test_play_input.scene'), $text, (New-Object System.Text.UTF8Encoding $false))
"owner=$ownerId"
