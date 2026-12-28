# 見本のシーンが、Editor.Cli の validate に通り、ヘッドレスの 300 コマの再生で警告もエラーも出さず、音の装置も開かないことを確かめる。
param(
    # プロジェクト（Samples/Demo）からの相対パス。
    [Parameter(Mandatory)][string]$Scene,
    # 結果の行に出す名前。
    [Parameter(Mandatory)][string]$Name,
    [string]$BinDir = (Join-Path $PSScriptRoot '..\Build\bin\Debug')
)
$ErrorActionPreference = 'Stop'
# 無いと、コードページ 932 の環境で、ログの日本語が化けて一致しない。
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new()
$FRAMES = 300

$cli = Join-Path $BinDir 'Editor.Cli.exe'
$runtime = Join-Path $BinDir 'Runtime.exe'
if (-not (Test-Path $cli) -or -not (Test-Path $runtime)) {
    Write-Output "Editor.Cli.exe か Runtime.exe が無い: $BinDir"
    exit 1
}
$project = (Resolve-Path (Join-Path $PSScriptRoot '..\Samples\Demo')).Path
try {
    $json = & $cli validate $Scene --project $project
    $code = $LASTEXITCODE
    $result = "$json" | ConvertFrom-Json
    if ($code -ne 0 -or $result.ok -ne $true) {
        throw "validate が通らない（終了コード $code）: $($result.issues | ConvertTo-Json -Compress -Depth 5)"
    }

    # 警告とエラーのログは標準エラーに出るので、標準出力と合わせて読む。
    $lines = @(& $runtime --scene $Scene --play --frames $FRAMES --fixed-delta 0.0166667 --debug-layer 2>&1 | ForEach-Object { "$_" })
    $code = $LASTEXITCODE
    # 警告が出ても、Runtime.exe の終了コードは 0 になる。
    $problems = @($lines | Where-Object { $_ -match '^\[(WARN|ERROR)\]' })
    if ($problems.Count -ne 0) { throw "警告かエラーが $($problems.Count) 行出た:`n$($problems -join "`n")" }
    if ($code -ne 0) { throw "Runtime.exe が終了コード $code で終わった:`n$(($lines | Select-Object -Last 10) -join "`n")" }
    if (-not ($lines -match "描いたフレーム: $FRAMES$")) { throw "$FRAMES コマを描かずに終わった" }
    # ヘッドレスの実行は、音の装置を開かない。開くと、テストの PC で音が出る。
    if ($lines -match '音の装置を開く') { throw 'ヘッドレスの実行が、音の装置を開いた' }
    Write-Output "$Name demo OK ($FRAMES frames)"
}
catch {
    Write-Output "$Name demo FAIL: $_"
    exit 1
}
