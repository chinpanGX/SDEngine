# 定期テストのワークフロー（.github/workflows/scheduled-tests.yml）を行で読み、起動の条件と権限を確かめる。
#   - on は schedule（平日の cron）と workflow_dispatch だけ。pull_request、pull_request_target、push があれば FAIL
#   - runs-on は self-hosted と sdengine-gpu、permissions は contents: read だけ
#   - concurrency は 1 つのグループで実行中の回を取り消さない、timeout-minutes は 360
#   - スクリプトの終了コードをジョブに返し、結果のファイルを要約に足す
# runner は public のリポジトリにつながる開発機なので、外の人が起動できる契機を 1 つでも見逃さないようにする。
# 自己検査として、一時の写しに push: などを足し、FAIL になることも確かめる。
# 実行: pwsh -NoProfile -File Tests/Check-ScheduledWorkflow.ps1 [-Path <ワークフローのファイル>]
# 終了コード: 0 = 通った、1 = 食い違いがあった
param(
    [string]$Path
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (-not $Path) { $Path = Join-Path $root '.github/workflows/scheduled-tests.yml' }

$forbiddenTriggers = @('pull_request', 'pull_request_target', 'push')

function Get-Indent([string]$line) { return $line.Length - $line.TrimStart(' ').Length }

function Test-Skippable([string]$line) {
    $t = $line.Trim()
    return ($t -eq '' -or $t.StartsWith('#'))
}

# 行 $start のキーの下にある、字下げの深い行（空行とコメントを除く）を返す。
function Get-ChildLines([string[]]$lines, [int]$start) {
    $parent = Get-Indent $lines[$start]
    $children = [System.Collections.Generic.List[string]]::new()
    for ($i = $start + 1; $i -lt $lines.Count; $i++) {
        if (Test-Skippable $lines[$i]) { continue }
        if ((Get-Indent $lines[$i]) -le $parent) { break }
        $children.Add($lines[$i])
    }
    return $children.ToArray()
}

# 子の行のうち、いちばん浅い字下げのキーの名前を返す。
function Get-DirectKeys([string[]]$children) {
    $keys = [System.Collections.Generic.List[string]]::new()
    if (-not $children) { return @() }
    $min = ($children | ForEach-Object { Get-Indent $_ } | Measure-Object -Minimum).Minimum
    foreach ($c in $children) {
        if ((Get-Indent $c) -ne $min) { continue }
        if ($c.Trim() -match '^["'']?([A-Za-z0-9_-]+)["'']?\s*:') { $keys.Add($Matches[1]) }
    }
    return $keys.ToArray()
}

function Find-TopLevel([string[]]$lines, [string]$key) {
    for ($i = 0; $i -lt $lines.Count; $i++) {
        if ($lines[$i] -match "^[""']?$([regex]::Escape($key))[""']?\s*:") { return $i }
    }
    return -1
}

# ワークフローのファイルを確かめ、食い違いの一覧を返す。空なら通過。
function Test-Workflow([string]$file) {
    $errs = [System.Collections.Generic.List[string]]::new()
    if (-not (Test-Path -LiteralPath $file)) {
        $errs.Add("ワークフローのファイルが無い: $file")
        return , $errs
    }
    # コメントを判定に入れないため、行頭が # の行を空にしてから読む。
    $lines = @(Get-Content -LiteralPath $file -Encoding utf8 | ForEach-Object { if ($_.Trim().StartsWith('#')) { '' } else { $_ } })

    if (-not ($lines -match '^name:\s*["'']?scheduled-tests["'']?\s*$')) {
        $errs.Add('name が scheduled-tests でない')
    }

    # 外の人が起動できる契機は、on の書き方（入れ子、1 行の配列）によらず、ファイルのどこにあっても止める。
    foreach ($t in $forbiddenTriggers) {
        $pattern = "(^\s*-?\s*[""']?$t[""']?\s*:)|([\[,\s]$t\s*[\],])|(^\s*-\s*$t\s*$)|(^[""']?on[""']?\s*:\s*$t\s*$)"
        if ($lines | Where-Object { $_ -match $pattern }) { $errs.Add("起動の条件に $t がある") }
    }

    $on = Find-TopLevel $lines 'on'
    if ($on -lt 0) {
        $errs.Add('on が無い')
    }
    elseif ($lines[$on] -notmatch ':\s*$') {
        $errs.Add('on は、キーを並べる形で書く（1 行の形は確かめられない）')
    }
    else {
        $onChildren = @(Get-ChildLines $lines $on)
        $keys = @(Get-DirectKeys $onChildren | Sort-Object)
        if (($keys -join ',') -ne 'schedule,workflow_dispatch') {
            $errs.Add("on のキーが schedule と workflow_dispatch だけでない: $($keys -join ', ')")
        }
        $crons = @($onChildren | Where-Object { $_ -match 'cron\s*:' })
        if ($crons.Count -ne 1 -or $crons[0] -notmatch 'cron\s*:\s*["'']0 2 \* \* 1-5["'']\s*$') {
            $errs.Add("cron が '0 2 * * 1-5' の 1 つだけでない")
        }
    }

    $runsOn = @($lines | Where-Object { $_ -match '^\s*runs-on\s*:' })
    if ($runsOn.Count -ne 1) {
        $errs.Add('runs-on が 1 つでない')
    }
    else {
        $labels = @()
        if ($runsOn[0] -match 'runs-on\s*:\s*\[(.*)\]\s*$') {
            $labels = @($Matches[1] -split ',' | ForEach-Object { $_.Trim().Trim('"', "'") } | Where-Object { $_ })
        }
        else {
            $idx = [array]::IndexOf($lines, $runsOn[0])
            $labels = @(@(Get-ChildLines $lines $idx) | Where-Object { $_.Trim() -match '^-\s*(.+)$' } | ForEach-Object { $_.Trim().Substring(1).Trim().Trim('"', "'") })
        }
        if ((@($labels | Sort-Object) -join ',') -ne 'sdengine-gpu,self-hosted') {
            $errs.Add("runs-on が self-hosted と sdengine-gpu でない: $($labels -join ', ')")
        }
    }

    # ジョブの permissions も含めて、どこでも contents: read 以外を与えない。
    $permIdx = @(for ($i = 0; $i -lt $lines.Count; $i++) { if ($lines[$i] -match '^\s*permissions\s*:') { $i } })
    if ((Find-TopLevel $lines 'permissions') -lt 0) { $errs.Add('トップの permissions が無い') }
    foreach ($i in $permIdx) {
        $children = @(Get-ChildLines $lines $i | ForEach-Object { $_.Trim() })
        if ($lines[$i] -notmatch ':\s*$' -or $children.Count -ne 1 -or $children[0] -notmatch '^contents\s*:\s*read\s*$') {
            $errs.Add("permissions が contents: read だけでない（$($i + 1) 行）")
        }
    }

    $conc = @(for ($i = 0; $i -lt $lines.Count; $i++) { if ($lines[$i] -match '^\s*concurrency\s*:') { $i } })
    if ($conc.Count -ne 1) {
        $errs.Add('concurrency が 1 つでない')
    }
    else {
        $children = @(Get-ChildLines $lines $conc[0] | ForEach-Object { $_.Trim() })
        if (-not ($children | Where-Object { $_ -match '^group\s*:\s*\S+' })) { $errs.Add('concurrency の group が無い') }
        if (-not ($children | Where-Object { $_ -match '^cancel-in-progress\s*:\s*false\s*$' })) { $errs.Add('concurrency の cancel-in-progress が false でない') }
    }

    $timeouts = @($lines | Where-Object { $_ -match '^\s*timeout-minutes\s*:' })
    if ($timeouts.Count -ne 1 -or $timeouts[0] -notmatch 'timeout-minutes\s*:\s*360\s*$') {
        $errs.Add('timeout-minutes が 360 の 1 つだけでない')
    }

    $text = $lines -join "`n"
    if ($text -notmatch 'Run-ScheduledTests\.ps1') { $errs.Add('Run-ScheduledTests.ps1 を実行していない') }
    if ($text -notmatch 'exit \$LASTEXITCODE') { $errs.Add('スクリプトの終了コードをジョブに返していない（exit $LASTEXITCODE）') }
    if ($text -notmatch 'if\s*:\s*always\(\)' -or $text -notmatch 'GITHUB_STEP_SUMMARY' -or $text -notmatch 'scheduled-results\.txt') {
        $errs.Add('if: always() の段で scheduled-results.txt を GITHUB_STEP_SUMMARY に足していない')
    }
    return , $errs
}

$errors = [System.Collections.Generic.List[string]]::new()
$result = Test-Workflow $Path
foreach ($e in $result) { $errors.Add("本物: $e") }

# 自己検査: 写しを壊すと FAIL になることを確かめる。本物が無いときは、壊す元が無いので行わない。
if (Test-Path -LiteralPath $Path) {
    $original = Get-Content -LiteralPath $Path -Raw -Encoding utf8
    $tmp = Join-Path ([System.IO.Path]::GetTempPath()) "check-scheduled-workflow-$PID.yml"
    $broken = [ordered]@{
        'push を足す'                = ($original -replace '(?m)^on:\s*$', "on:`n  push:`n    branches: [main]")
        'pull_request を足す'        = ($original -replace '(?m)^on:\s*$', "on:`n  pull_request:")
        'pull_request_target を足す' = ($original -replace '(?m)^on:\s*$', "on:`n  pull_request_target:")
        'on を 1 行の配列にする'     = ($original -replace '(?m)^on:\s*$', "on: [push, workflow_dispatch]`nold-on:")
        'permissions に書き込みを足す' = ($original -replace '(?m)^(\s*)contents:\s*read\s*$', "`$1contents: read`n`$1pull-requests: write")
        'runs-on を GitHub の runner にする' = ($original -replace 'runs-on:.*', 'runs-on: windows-11-arm')
        'cancel-in-progress を true にする' = ($original -replace 'cancel-in-progress:\s*false', 'cancel-in-progress: true')
        'timeout-minutes を変える'   = ($original -replace 'timeout-minutes:\s*360', 'timeout-minutes: 60')
        '終了コードを返さない'        = ($original -replace 'exit \$LASTEXITCODE', '')
    }
    try {
        foreach ($name in $broken.Keys) {
            $content = $broken[$name]
            if ($content -eq $original) {
                $errors.Add("自己検査: 写しを壊せなかった（$name）")
                continue
            }
            [System.IO.File]::WriteAllText($tmp, $content, [System.Text.UTF8Encoding]::new($false))
            if ((Test-Workflow $tmp).Count -eq 0) { $errors.Add("自己検査: 壊した写しが通った（$name）") }
        }
    }
    finally {
        Remove-Item -LiteralPath $tmp -Force -ErrorAction SilentlyContinue
    }
}

if ($errors.Count -gt 0) {
    $errors | ForEach-Object { Write-Output "FAIL: $_" }
    exit 1
}
Write-Output 'PASS: scheduled-tests.yml の起動の条件、runs-on、permissions、concurrency、timeout-minutes'
exit 0
