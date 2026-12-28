# 進める役が使うスクリプトが、ほかの git の動きと重なっても止まらないことを、一時フォルダのリポジトリで確かめる。
#   - Tools/Invoke-RequirementOps.ps1: index.lock が残る間は失敗し（ロックは消さない）、途中で消えると成功する
#   - Tools/Watch-Worktrees.ps1: git status が index.lock を取らない呼び方になっている
#   - Tools/Invoke-SecurityScan.ps1: スキャンの間に枝が無くなっても、タスクに元の枝の名前を書く
# 本物のスキャン（claude の呼び出し）もネットワークも使わない。スキャンとタスクの作成は、偽物に差し替える。
# 実行: pwsh -NoProfile -File Tests/Check-OpsScripts.ps1
# 終了コード: 0 = 通った、1 = 食い違いがあった
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$tools = Join-Path (Split-Path -Parent $PSScriptRoot) 'Tools'
$ops = Join-Path $tools 'Invoke-RequirementOps.ps1'
$tmp = Join-Path ([System.IO.Path]::GetTempPath()) ("ops-scripts-check-" + [guid]::NewGuid().ToString('N'))
$errors = [System.Collections.Generic.List[string]]::new()

function Invoke-Checked([string]$Dir, [string[]]$GitArgs) {
    $out = & git -C $Dir @GitArgs 2>&1 | ForEach-Object { "$_" }
    if ($LASTEXITCODE -ne 0) { throw "git $($GitArgs -join ' ') が失敗した: $($out -join ' ')" }
    return $out
}
function New-Repo([string]$Dir) {
    & git init -q -b main $Dir
    if ($LASTEXITCODE -ne 0) { throw 'リポジトリを作れなかった' }
    Invoke-Checked $Dir @('config', 'user.name', 'check') | Out-Null
    Invoke-Checked $Dir @('config', 'user.email', 'check@example.invalid') | Out-Null
    Invoke-Checked $Dir @('config', 'core.hooksPath', $hooks) | Out-Null
    Invoke-Checked $Dir @('config', 'core.autocrlf', 'false') | Out-Null
    Invoke-Checked $Dir @('config', 'commit.gpgsign', 'false') | Out-Null
    Set-Content -LiteralPath (Join-Path $Dir 'base.txt') -Value 'base' -NoNewline
    Invoke-Checked $Dir @('add', '-A') | Out-Null
    Invoke-Checked $Dir @('commit', '-q', '-m', 'base') | Out-Null
}

try {
    $null = New-Item -ItemType Directory -Path $tmp
    $hooks = Join-Path $tmp '.nohooks'
    $null = New-Item -ItemType Directory -Path $hooks

    # 1. index.lock が残る間は、今までと同じ形で失敗する。ロックは消さない。
    $repo = Join-Path $tmp 'repo'
    New-Repo $repo
    $lock = Join-Path $repo '.git/index.lock'
    Set-Content -LiteralPath (Join-Path $repo 'a.txt') -Value 'a' -NoNewline
    $null = New-Item -ItemType File -Path $lock
    $out = & pwsh -NoProfile -File $ops -WorkTree $repo -Action snapshot 2>&1 | ForEach-Object { "$_" }
    if ($LASTEXITCODE -ne 1) { $errors.Add("ロックが残るのに、終了コードが $LASTEXITCODE だった") }
    if (($out -join "`n") -notmatch 'git add -A failed:[\s\S]*index\.lock') { $errors.Add("失敗の出力の形が違う: $($out -join ' ')") }
    if (-not (Test-Path -LiteralPath $lock)) { $errors.Add('ほかのプロセスのロックを消した') }

    # 2. やり直しの間にロックが消えると、成功する。
    $log = Join-Path $tmp 'snapshot.txt'
    $proc = Start-Process pwsh -ArgumentList @('-NoProfile', '-File', $ops, '-WorkTree', $repo, '-Action', 'snapshot') `
        -RedirectStandardOutput $log -PassThru -WindowStyle Hidden
    # スクリプトが git を呼んでロックに当たるまで待ってから消す。早く消えても成功するので、遅い PC でも失敗にはならない。
    Start-Sleep -Seconds 3
    Remove-Item -LiteralPath $lock -Force
    if (-not $proc.WaitForExit(60000)) { $proc.Kill(); throw 'snapshot が終わらなかった' }
    $text = Get-Content -LiteralPath $log -Raw
    if ($proc.ExitCode -ne 0 -or $text -notmatch 'HASH=[0-9a-f]{40}') { $errors.Add("ロックが消えたのに成功しなかった（終了コード $($proc.ExitCode)）: $text") }

    # 3. 見張りの git status は、ロックを取らない呼び方にする。取ると、同じ worktree のコミットとぶつかる。
    $statusCalls = @(Select-String -LiteralPath (Join-Path $tools 'Watch-Worktrees.ps1') -Pattern '\bstatus --porcelain')
    if ($statusCalls.Count -eq 0 -or @($statusCalls | Where-Object { $_.Line -notmatch '--no-optional-locks' }).Count -gt 0) {
        $errors.Add('Watch-Worktrees.ps1 の git status に --no-optional-locks が無い')
    }

    # 4. スキャンの間に枝が無くなっても、タスクに元の枝の名前を書く。
    if (-not (Get-Command python -ErrorAction SilentlyContinue)) {
        Write-Output 'SKIP: python が無いので、Invoke-SecurityScan.ps1 は確かめていない'
    } else {
        $scanRepo = Join-Path $tmp 'scan'
        New-Repo $scanRepo
        Invoke-Checked $scanRepo @('switch', '-q', '-c', 'impl/x') | Out-Null
        $null = New-Item -ItemType Directory -Path (Join-Path $scanRepo 'src')
        Set-Content -LiteralPath (Join-Path $scanRepo 'src/a.txt') -Value 'a' -NoNewline
        Invoke-Checked $scanRepo @('add', '-A') | Out-Null
        Invoke-Checked $scanRepo @('commit', '-q', '-m', 'change') | Out-Null

        # 本物の New-Task.ps1 は work にタスクを書くので、スクリプトを写して、隣に偽物を置く。
        $fakeTools = Join-Path $tmp 'Tools'
        $plugin = Join-Path $tmp 'plugin'
        $null = New-Item -ItemType Directory -Path (Join-Path $fakeTools 'Docs'), (Join-Path $plugin 'scripts')
        Copy-Item -LiteralPath (Join-Path $tools 'Invoke-SecurityScan.ps1') -Destination $fakeTools
        $taskLog = Join-Path $tmp 'tasks.txt'
        Set-Content -LiteralPath (Join-Path $fakeTools 'Docs/New-Task.ps1') -Encoding utf8 -Value @"
param([string]`$Title, [string]`$Source, [string]`$Note)
Add-Content -LiteralPath '$taskLog' -Value `$Source -Encoding utf8
"@
        # 偽物のスキャン: 報告を書き、マージのあとと同じように、worktree を枝の無い状態にする。
        Set-Content -LiteralPath (Join-Path $plugin 'scripts/cli.py') -Encoding utf8 -Value @'
import os, subprocess, sys
worktree = sys.argv[1]
report = os.path.join(sys.argv[sys.argv.index('--output') + 1], 'CLAUDE-SECURITY-check')
os.makedirs(report)
with open(os.path.join(report, 'r.sarif'), 'w') as f:
    f.write('{"runs":[{"results":[{"level":"error","ruleId":"R1","message":{"text":"m"},"locations":'
            '[{"physicalLocation":{"artifactLocation":{"uri":"src/a.txt"},"region":{"startLine":1}}}]}]}]}')
subprocess.check_call(['git', '-C', worktree, 'checkout', '-q', '--detach'])
'@
        $out = & pwsh -NoProfile -File (Join-Path $fakeTools 'Invoke-SecurityScan.ps1') -WorkTree $scanRepo -Base main `
            -Surface src -PluginDir $plugin 2>&1 | ForEach-Object { "$_" }
        if ($LASTEXITCODE -ne 0 -or ($out -join "`n") -notmatch 'SECURITY_SCAN DONE findings=1 tasks=1') {
            $errors.Add("枝が無くなったあとのスキャンが終わらなかった（終了コード $LASTEXITCODE）: $($out | Select-Object -Last 3)")
        }
        $source = if (Test-Path -LiteralPath $taskLog) { Get-Content -LiteralPath $taskLog -Raw -Encoding utf8 } else { '' }
        if ($source -notmatch 'impl/x') { $errors.Add("タスクの出どころに元の枝の名前が無い: $source") }
    }
} catch {
    $errors.Add("実行できなかった: $_")
} finally {
    if (Test-Path -LiteralPath $tmp) { Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue }
}

if ($errors.Count -gt 0) {
    $errors | ForEach-Object { Write-Output "FAIL: $_" }
    exit 1
}
Write-Output 'PASS: 進める役のスクリプトが、ほかの git の動きと重なっても止まらない'
exit 0
