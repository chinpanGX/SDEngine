# Tools/Install-TestRunner.ps1 -Check の 4 つの判定を、偽の gh と偽の schtasks で確かめる。
#   (1) 全部が合う応答では、OK: の行が 4 つで、終了コード 0
#   (2) runner が offline、ラベルが無い、承認の設定が違う、タスクがある、のどれか 1 つだけを外すと、
#       外した項目だけが FAIL: になり、終了コード 1
# 本物の GitHub とタスク スケジューラに触れないため、gh と schtasks は PATH の先頭に置いた .cmd にする。
# 実行: pwsh -NoProfile -File Tests/Check-TestRunner.ps1
# 終了コード: 0 = 通った、1 = 食い違いがあった
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$OutputEncoding = [System.Text.Encoding]::UTF8
$root = Split-Path -Parent $PSScriptRoot
$script = Join-Path $root 'Tools/Install-TestRunner.ps1'
$errors = [System.Collections.Generic.List[string]]::new()
$runnerName = 'sd-test-runner'

$tmp = Join-Path ([System.IO.Path]::GetTempPath()) ("sd-runner-" + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Path $tmp | Out-Null

# 偽の gh は、API のパスごとに、環境変数で渡した JSON のファイルを返す。知らないパスと書き込みは失敗にする
$fakeDir = Join-Path $tmp 'fakebin'
New-Item -ItemType Directory -Path $fakeDir | Out-Null
Set-Content -LiteralPath (Join-Path $fakeDir 'gh.cmd') -Encoding ascii -Value "@echo off`r`npwsh -NoProfile -File `"%~dp0fake-gh.ps1`" %*`r`nexit /b %ERRORLEVEL%`r`n"
Set-Content -LiteralPath (Join-Path $fakeDir 'fake-gh.ps1') -Encoding utf8NoBOM -Value @'
if ($args[0] -ne 'api' -or $args -contains '-X' -or $args -contains '--method') { [Console]::Error.WriteLine("fake gh: unexpected: $($args -join ' ')"); exit 2 }
switch -Regex ($args[1]) {
    '^repos/o/r/actions/runners(\?.*)?$' { Get-Content -Raw -LiteralPath $env:FAKE_GH_RUNNERS; exit 0 }
    '^repos/o/r/actions/permissions/fork-pr-contributor-approval$' { Get-Content -Raw -LiteralPath $env:FAKE_GH_APPROVAL; exit 0 }
}
[Console]::Error.WriteLine("fake gh: unknown path: $($args[1])")
exit 2
'@
# 偽の schtasks は、/Query のときだけ FAKE_SCHTASKS_EXIT を返す（0 = タスクがある）
Set-Content -LiteralPath (Join-Path $fakeDir 'schtasks.cmd') -Encoding ascii -Value "@echo off`r`nif /i not `"%~1`"==`"/Query`" exit /b 2`r`nexit /b %FAKE_SCHTASKS_EXIT%`r`n"
$env:PATH = "$fakeDir;$env:PATH"

function Invoke-Case([string]$name, [string]$status, [string[]]$labels, [string]$policy, [int]$taskExit, [string[]]$expectFail) {
    $runners = @{ total_count = 1; runners = @(@{ id = 1; name = $runnerName; os = 'Windows'; status = $status; busy = $false
                labels = @($labels | ForEach-Object { @{ name = $_; type = 'custom' } }) }) }
    $env:FAKE_GH_RUNNERS = Join-Path $tmp "$name-runners.json"
    $env:FAKE_GH_APPROVAL = Join-Path $tmp "$name-approval.json"
    $runners | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $env:FAKE_GH_RUNNERS -Encoding utf8NoBOM
    @{ approval_policy = $policy } | ConvertTo-Json | Set-Content -LiteralPath $env:FAKE_GH_APPROVAL -Encoding utf8NoBOM
    $env:FAKE_SCHTASKS_EXIT = "$taskExit"

    $out = @(& pwsh -NoProfile -File $script -Check -Repo 'o/r' -RunnerName $runnerName 2>&1 | ForEach-Object { "$_" })
    $code = $LASTEXITCODE
    $expectCode = if ($expectFail.Count -gt 0) { 1 } else { 0 }
    if ($code -ne $expectCode) { $errors.Add("${name}: 終了コード $code（期待 $expectCode）: $($out -join ' / ')") }
    foreach ($item in 'runner', 'label', 'approval', 'task') {
        $want = if ($expectFail -contains $item) { 'FAIL' } else { 'OK' }
        $lines = @($out | Where-Object { $_ -match "^(OK|FAIL): $item\b" })
        if ($lines.Count -ne 1 -or $lines[0] -notmatch "^${want}: ") { $errors.Add("${name}: $item は $want の 1 行のはず: $($out -join ' / ')") }
    }
}

if (-not (Test-Path -LiteralPath $script)) {
    $errors.Add("スクリプトが無い: $script")
} else {
    $good = @('self-hosted', 'Windows', 'ARM64', 'sdengine-gpu')
    Invoke-Case 'all-ok' 'online' $good 'all_external_contributors' 1 @()
    Invoke-Case 'offline' 'offline' $good 'all_external_contributors' 1 @('runner')
    Invoke-Case 'no-label' 'online' @('self-hosted', 'Windows', 'ARM64') 'all_external_contributors' 1 @('label')
    Invoke-Case 'approval' 'online' $good 'first_time_contributors' 1 @('approval')
    Invoke-Case 'task' 'online' $good 'all_external_contributors' 0 @('task')
}

Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue
if ($errors.Count -gt 0) {
    $errors | ForEach-Object { Write-Output "FAIL: $_" }
    exit 1
}
Write-Output 'PASS: Install-TestRunner.ps1 -Check の 4 つの判定'
exit 0
