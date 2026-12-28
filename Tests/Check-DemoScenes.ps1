# シーンを移り合う見本（title、stage1、stage2）が、Editor.Cli の validate に通り、ヘッドレスの 300 コマの再生で
# 順に切り替わって、警告もエラーも出さないことを確かめる。スクリプトの DLL は、先に Tools/Build-Scripts.ps1 で作る。
param(
    [string]$BinDir = (Join-Path $PSScriptRoot '..\Build\bin\Debug')
)
$ErrorActionPreference = 'Stop'
# 無いと、コードページ 932 の環境で、ログの日本語が化けて一致しない。
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new()
$FRAMES = 300
$EXPECTED = 'title -> stage1, stage1 -> stage2, stage2 -> title'

$cli = Join-Path $BinDir 'Editor.Cli.exe'
$runtime = Join-Path $BinDir 'Runtime.exe'
$project = (Resolve-Path (Join-Path $PSScriptRoot '..\Samples\Demo')).Path
try {
    foreach ($file in $cli, $runtime, (Join-Path $project 'Library\ScriptAssemblies\Assembly-Cpp.dll')) {
        if (-not (Test-Path $file)) { throw "ファイルが無い: $file" }
    }
    foreach ($name in 'title', 'stage1', 'stage2') {
        $json = & $cli validate "Assets/Scenes/$name.scene" --project $project
        $code = $LASTEXITCODE
        $result = "$json" | ConvertFrom-Json
        if ($code -ne 0 -or $result.ok -ne $true) {
            throw "$name の validate が通らない（終了コード $code）: $($result.issues | ConvertTo-Json -Compress -Depth 5)"
        }
    }

    # 警告とエラーのログは標準エラーに出るので、標準出力と合わせて読む。
    $scene = Join-Path $project 'Assets\Scenes\title.scene'
    $lines = @(& $runtime --scene $scene --project-dir $project --frames $FRAMES --fixed-delta 0.0333333 --debug-layer 2>&1 |
            ForEach-Object { "$_" })
    $code = $LASTEXITCODE
    # 警告が出ても、Runtime.exe の終了コードは 0 になる。
    $problems = @($lines | Where-Object { $_ -match '^\[(WARN|ERROR)\]' })
    if ($problems.Count -ne 0) { throw "警告かエラーが $($problems.Count) 行出た:`n$($problems -join "`n")" }
    if ($code -ne 0) { throw "Runtime.exe が終了コード $code で終わった:`n$(($lines | Select-Object -Last 10) -join "`n")" }
    # 300 コマは 10 秒。3 秒ごとに切り替わるので 3 回になる。
    $switches = @($lines | Where-Object { $_ -match 'SceneSwitcher: (.+)$' } | ForEach-Object { $_ -replace '^.*SceneSwitcher: ', '' }) -join ', '
    if ($switches -cne $EXPECTED) { throw "切り替えの順が違う: 「$switches」（期待は「$EXPECTED」）" }
    Write-Output "Demo scenes OK ($FRAMES frames)"
}
catch {
    Write-Output "Demo scenes FAIL: $_"
    exit 1
}
