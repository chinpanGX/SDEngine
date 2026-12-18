# 定期テストのスクリプトを、一時フォルダに作ったリポジトリと origin（ローカルの bare リポジトリ）で -DryRun で動かし、
# 画像の候補を main に入れる段が、push、PR の作成、PR のマージの順に出ることを確かめる。
# -DryRun は候補の有無を知らないので、候補があるときの段を出す。
# 写したスクリプトだけを動かす。PATH の先頭に偽の gh を置き、-DryRun が gh も push も呼ばないことも確かめる。
# -Register が、ワークフローに移ったことを出して終了コード 2 で終わり、タスク スケジューラに触らないことも確かめる。
# 本物の SDEngine-scheduled にも、GitHub にも触らない。
# 実行: pwsh -NoProfile -File Tests/Check-ScheduledTests.ps1
# 終了コード: 0 = 通った、1 = 食い違いがあった
$ErrorActionPreference = 'Stop'
$name = 'Run-ScheduledTests.ps1'
$script = Join-Path (Split-Path -Parent $PSScriptRoot) "Tools/$name"
$tmp = Join-Path ([System.IO.Path]::GetTempPath()) ("scheduled-tests-check-" + [guid]::NewGuid().ToString('N'))
$errors = [System.Collections.Generic.List[string]]::new()

function Invoke-Checked([string]$Dir, [string[]]$GitArgs) {
    $out = & git -C $Dir @GitArgs 2>&1 | ForEach-Object { "$_" }
    if ($LASTEXITCODE -ne 0) { throw "git $($GitArgs -join ' ') が失敗した: $($out -join ' ')" }
    return $out
}

$savedPath = $env:PATH
try {
    $null = New-Item -ItemType Directory -Path $tmp
    $hooks = Join-Path $tmp '.nohooks'
    $null = New-Item -ItemType Directory -Path $hooks
    $origin = Join-Path $tmp 'origin.git'
    $repo = Join-Path $tmp 'repo'
    # スクリプトは、repo の隣の SDEngine-scheduled を worktree にする。
    $wt = Join-Path $tmp 'SDEngine-scheduled'
    $bin = Join-Path $tmp 'bin'
    $ghMark = Join-Path $tmp 'gh-called.txt'
    $null = New-Item -ItemType Directory -Path $bin
    # 呼ばれたら印を残して失敗する偽の gh。本物の gh が先に見つからないように PATH の先頭に置く。
    Set-Content -LiteralPath (Join-Path $bin 'gh.cmd') -Value "@echo %* >> `"$ghMark`"`r`n@exit /b 1`r`n" -NoNewline

    & git init -q --bare -b main $origin
    if ($LASTEXITCODE -ne 0) { throw 'bare リポジトリを作れなかった' }
    & git clone -q $origin $repo 2>$null
    Invoke-Checked $repo @('config', 'user.name', 'check') | Out-Null
    Invoke-Checked $repo @('config', 'user.email', 'check@example.invalid') | Out-Null
    Invoke-Checked $repo @('config', 'core.hooksPath', $hooks) | Out-Null
    Invoke-Checked $repo @('config', 'core.autocrlf', 'false') | Out-Null
    Invoke-Checked $repo @('config', 'commit.gpgsign', 'false') | Out-Null
    Invoke-Checked $repo @('switch', '-q', '-c', 'main') | Out-Null
    $null = New-Item -ItemType Directory -Path (Join-Path $repo 'Tools')
    Copy-Item -LiteralPath $script -Destination (Join-Path $repo "Tools/$name")
    Invoke-Checked $repo @('add', '-A') | Out-Null
    Invoke-Checked $repo @('commit', '-q', '-m', 'base') | Out-Null
    Invoke-Checked $repo @('push', '-q', 'origin', 'main') | Out-Null

    $env:PATH = "$bin;$savedPath"
    $out = @(& pwsh -NoProfile -File (Join-Path $repo "Tools/$name") -DryRun -Force 2>&1 | ForEach-Object { "$_" })
    $code = $LASTEXITCODE
    $env:PATH = $savedPath
    $text = $out -join "`n"

    if ($code -ne 0) { $errors.Add("終了コードが $code（0 のはず）: $text") }
    if ($text -notmatch 'SCHEDULED DRYRUN') { $errors.Add("SCHEDULED DRYRUN が出ていない: $text") }
    $steps = @(
        @{ Label = 'push'; Pattern = 'push origin scheduled-tests' },
        @{ Label = 'PR の作成'; Pattern = 'gh pr create --base main --head scheduled-tests' },
        @{ Label = 'マージ'; Pattern = 'gh pr merge \S+ --merge' })
    $prev = -1
    foreach ($s in $steps) {
        $m = [regex]::Match($text, $s.Pattern)
        if (-not $m.Success) { $errors.Add("$($s.Label) の段（$($s.Pattern)）が出ていない: $text"); continue }
        if ($m.Index -le $prev) { $errors.Add("$($s.Label) の段が前の段より先に出た: $text") }
        $prev = $m.Index
    }
    if (Test-Path -LiteralPath $ghMark) { $errors.Add("-DryRun なのに gh が呼ばれた: $(Get-Content -LiteralPath $ghMark -Raw)") }
    if (@(git -C $origin branch --list 'scheduled-tests').Count -gt 0) { $errors.Add('-DryRun なのに origin に scheduled-tests が push された') }
    if (Test-Path -LiteralPath (Join-Path $wt '.git')) { $errors.Add('-DryRun なのに worktree が作られた') }

    # -Register はワークフローに移ったことを出して終わり、タスク スケジューラに触らないこと。
    # 本物のタスクの有無と中身を前後で比べる。登録すると、写したスクリプトのパスに書き換わる。
    $taskName = 'SDEngine scheduled tests'
    function Get-TaskState {
        $task = Get-ScheduledTask -TaskName $taskName -ErrorAction SilentlyContinue
        if (-not $task) { return '(none)' }
        return (@($task.Actions | ForEach-Object { "$($_.Execute) $($_.Arguments) $($_.WorkingDirectory)" }) -join '|')
    }
    $before = Get-TaskState
    $env:PATH = "$bin;$savedPath"
    $regOut = @(& pwsh -NoProfile -File (Join-Path $repo "Tools/$name") -Register 2>&1 | ForEach-Object { "$_" })
    $regCode = $LASTEXITCODE
    $env:PATH = $savedPath
    $regText = $regOut -join "`n"
    if ($regCode -ne 2) { $errors.Add("-Register の終了コードが $regCode（2 のはず）: $regText") }
    if ($regText -notmatch 'scheduled-tests\.yml') { $errors.Add("-Register がワークフロー（scheduled-tests.yml）を案内していない: $regText") }
    $after = Get-TaskState
    if ($after -ne $before) { $errors.Add("-Register でタスク スケジューラのタスクが変わった: 前 $before / 後 $after") }
    if (Test-Path -LiteralPath $ghMark) { $errors.Add("-Register で gh が呼ばれた: $(Get-Content -LiteralPath $ghMark -Raw)") }
} catch {
    $errors.Add("実行できなかった: $_")
} finally {
    $env:PATH = $savedPath
    if (Test-Path -LiteralPath $tmp) { Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue }
}

if ($errors.Count -gt 0) {
    $errors | ForEach-Object { Write-Output "FAIL: $_" }
    exit 1
}
Write-Output 'PASS: 定期テストの -DryRun が、候補の push、PR の作成、PR のマージの順に段を出す。-Register は終了コード 2 で、タスクに触らない'
exit 0
