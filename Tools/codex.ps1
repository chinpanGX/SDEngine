# Hand one task to Codex (codex exec) with a fixed prompt, and print only Codex's report (D-PH-21).
# ASCII only: Windows PowerShell 5.1 reads a UTF-8 file without BOM as the ANSI code page.
# The prompts are the templates in Tools\codex\ (Japanese, UTF-8). The roles are in docs/development-rules.md section 3.
#
#   pwsh -NoProfile -File Tools\codex.ps1 impl   -Id FR-RHI-02 [-Note <text>]
#   pwsh -NoProfile -File Tools\codex.ps1 fix    -Id FR-RHI-01 [-Note <text>]   fix the failures of RunTests only
#   pwsh -NoProfile -File Tools\codex.ps1 review -Id FR-RHI-02 [-Base HEAD] [-Head <commit>] [-Verify <path or one line>]
#     -Head other than HEAD reviews only the commits Base...Head, not the working tree (a postponed review, D-PH-27)
#   pwsh -NoProfile -File Tools\codex.ps1 review -Id FR-RHI-02 -Since <snapshot> -Note <previous findings> [-Verify ...]
#     re-review after a fix: only git diff <snapshot> (the snapshot is 'git stash create' before the fix, D-PH-30)
#   pwsh -NoProfile -File Tools\codex.ps1 docs   -Decisions D-ENG-59,D-ENG-60 -Files docs\a.md,docs\b.md [-Note <text>]
#   add -DryRun to print the prompt without running Codex
#
# Model and reasoning effort (D-PH-24, D-PH-26): gpt-6.2-sol with medium for impl, fix and docs; gpt-6.2-astra with high for review.
# -Model and -Effort override them. The global ~/.codex/config.toml is not used for these two.
# fix resumes the newest impl or fix session of the same -Id in the same worktree (codex exec resume),
# so Codex does not read AGENTS.md, the plan and the code again. -NewSession starts a new one instead.
# But if the last turn of that session had more than $MaxResumeInput input tokens, fix starts a new session:
# every turn of a resumed session sends its whole history again, which costs more than reading again (D-PH-30).
# Codex starts with the features this work does not use turned off ($DisabledFeatures, D-PH-30).
# review always starts a new session (it must not see how the code was written, development-rules section 3).
# When Codex stops at its usage limit, the script prints 'limit   : reached' (and 'retry   : <time>' if Codex
# gave one) and exits with 75. For impl and fix the caller hands the same prompt (-DryRun) to a Sonnet subagent;
# a review is postponed to the end of the group, and docs waits for the limit to reset (D-PH-27, D-PH-24).
#
# impl, fix and review run in the implementation worktree (-WorkTree, default C:\Work\SDEngine-impl, D-ENV-12).
# docs runs in the main folder (-MainRepo, default C:\Work\SDEngine).
# Reports go to <MainRepo>\Build\codex\: <time>-<task>-<id>.md (impl, fix, docs) or .json (review), and Codex's log as .log.
# Read the report only, not the log.
param(
    [Parameter(Position = 0, Mandatory = $true)]
    [ValidateSet('impl', 'fix', 'review', 'docs')]
    [string]$Task,

    [string]$Id = '',
    [string]$Base = 'main',
    [string]$Head = 'HEAD',
    [string]$Verify = '(not given)',
    [string]$Since = '',
    [string[]]$Decisions = @(),
    [string[]]$Files = @(),
    [string]$Note = '(none)',
    [string]$WorkTree = 'C:\Work\SDEngine-impl',
    [string]$MainRepo = 'C:\Work\SDEngine',
    [string]$Model = '',
    [string]$Effort = '',
    [switch]$NewSession,
    [switch]$DryRun
)

$ErrorActionPreference = 'Stop'
# Without this, Windows PowerShell 5.1 pipes the Japanese prompt to codex as '?'.
$OutputEncoding = New-Object System.Text.UTF8Encoding($false)
[Console]::OutputEncoding = $OutputEncoding
# pwsh -File passes "-Files a,b" as one string, so split on commas here.
$Decisions = @($Decisions | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$Files = @($Files | ForEach-Object { $_ -split ',' } | Where-Object { $_ })

function Get-Template([string]$name) {
    $path = Join-Path $PSScriptRoot "codex\$name"
    return [System.IO.File]::ReadAllText($path, [System.Text.Encoding]::UTF8)
}

function Find-PlanFile([string]$dir, [string]$id) {
    $hits = @(Get-ChildItem -LiteralPath (Join-Path $dir 'docs') -Recurse -File -Filter "$id.md")
    if ($hits.Count -ne 1) { throw "The work plan file $id.md was found $($hits.Count) times under $dir\docs (expected 1)." }
    return $hits[0].FullName.Substring($dir.Length + 1).Replace('\', '/')
}

function Assert-WorkTree([string]$dir) {
    if (-not (Test-Path -LiteralPath $dir)) {
        throw "The worktree $dir does not exist. Create it: git worktree add $dir -b impl/<number> main (development-rules section 5)."
    }
    $branch = (& git -C $dir branch --show-current).Trim()
    if ($branch -notlike 'impl/*') { throw "The worktree $dir is on '$branch', not on an impl/<number> branch (D-ENV-12)." }
    return $branch
}

$LimitExitCode = 75
$MaxResumeInput = 60000
$DisabledFeatures = @('plugins', 'apps', 'multi_agent', 'computer_use', 'browser_use', 'in_app_browser',
    'image_generation', 'goals', 'tool_suggest', 'skill_search')

# Input tokens of the last turn of a Codex session, read from its record under ~/.codex/sessions (-1 if unknown).
function Get-LastInputTokens([string]$sid) {
    $codexHome = if ($env:CODEX_HOME) { $env:CODEX_HOME } else { Join-Path $HOME '.codex' }
    $dir = Join-Path $codexHome 'sessions'
    if (-not (Test-Path -LiteralPath $dir)) { return -1 }
    $file = Get-ChildItem -LiteralPath $dir -Recurse -File -Filter "*$sid.jsonl" -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $file) { return -1 }
    $last = -1
    foreach ($line in [System.IO.File]::ReadLines($file.FullName)) {
        if ($line -match '"last_token_usage":\{"input_tokens":(\d+)') { $last = [int]$Matches[1] }
    }
    return $last
}
if (-not $Model) { $Model = if ($Task -eq 'review') { 'gpt-6.2-astra' } else { 'gpt-6.2-sol' } }
if (-not $Effort) { $Effort = if ($Task -eq 'review') { 'high' } else { 'medium' } }

# The session id of the newest impl or fix run of $id in $dir, read from the header of Codex's log ('' if none).
function Find-SessionId([string]$logDir, [string]$id, [string]$dir) {
    $logs = @(Get-ChildItem -LiteralPath $logDir -File -Filter "*-*-$id.log" -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match "^\d{8}-\d{6}-(impl|fix)-$([regex]::Escape($id))\.log$" } |
        Sort-Object Name -Descending)
    foreach ($l in $logs) {
        $head = @(Get-Content -LiteralPath $l.FullName -TotalCount 15 -Encoding UTF8)
        $wd = $head | Where-Object { $_ -like 'workdir: *' } | Select-Object -First 1
        $sid = $head | Where-Object { $_ -like 'session id: *' } | Select-Object -First 1
        if (-not $wd -or -not $sid) { continue }
        if ($wd.Substring(9).Trim().TrimEnd('\') -ne $dir.TrimEnd('\')) { continue }
        return $sid.Substring(12).Trim()
    }
    return ''
}

# Codex stopped at its usage limit if the end of its log says so. Returns @(reached, retry time or '').
function Test-UsageLimit([string]$logPath) {
    if (-not (Test-Path -LiteralPath $logPath)) { return @($false, '') }
    $tail = (Get-Content -LiteralPath $logPath -Tail 30 -Encoding UTF8) -join "`n"
    if ($tail -notmatch '(?i)usage limit|usage_limit|rate limit|rate_limit|429 Too Many Requests|quota exceeded|insufficient_quota') {
        return @($false, '')
    }
    $retry = ''
    if ($tail -match '(?i)try again (at|in) ([^\r\n]+?)\.?(\r?\n|$)') { $retry = "$($Matches[1]) $($Matches[2])" }
    return @($true, $retry)
}

$schemaArgs = @()
switch ($Task) {
    'impl' {
        if (-not $Id) { throw 'impl needs -Id.' }
        $workDir = $WorkTree
        $branch = Assert-WorkTree $workDir
        $prompt = (Get-Template 'impl.md').Replace('{{ID}}', $Id).Replace('{{PLAN}}', (Find-PlanFile $workDir $Id)).Replace('{{NOTE}}', $Note)
        $ext = 'md'
    }
    'fix' {
        if (-not $Id) { throw 'fix needs -Id (the requirement the failures belong to).' }
        $workDir = $WorkTree
        $branch = Assert-WorkTree $workDir
        $prompt = (Get-Template 'fix.md').Replace('{{ID}}', $Id).Replace('{{PLAN}}', (Find-PlanFile $workDir $Id)).Replace('{{NOTE}}', $Note)
        $ext = 'md'
    }
    'review' {
        if (-not $Id) { throw 'review needs -Id.' }
        $workDir = $WorkTree
        $branch = Assert-WorkTree $workDir
        if ($Since) {
            if ($Note -eq '(none)') { throw 'review -Since needs -Note (the findings of the previous review).' }
            $scope = (Get-Template 'review-scope-since.md').Replace('{{SINCE}}', $Since).Replace('{{NOTE}}', $Note)
        } else {
            $scope = (Get-Template 'review-scope-full.md').Replace('{{BASE}}', $Base).Replace('{{HEAD}}', $Head)
        }
        $prompt = (Get-Template 'review.md').Replace('{{SCOPE}}', $scope.TrimEnd() + "`n`n").Replace('{{ID}}', $Id).Replace('{{PLAN}}', (Find-PlanFile $workDir $Id)).Replace('{{VERIFY}}', $Verify)
        $schemaArgs = @('--output-schema', (Join-Path $PSScriptRoot 'codex\review-schema.json'))
        $ext = 'json'
    }
    'docs' {
        if ($Decisions.Count -eq 0 -or $Files.Count -eq 0) { throw 'docs needs -Decisions and -Files.' }
        $workDir = $MainRepo
        $branch = (& git -C $workDir branch --show-current).Trim()
        $fileList = ($Files | ForEach-Object { '  - `' + $_.Replace('\', '/') + '`' }) -join "`n"
        $prompt = (Get-Template 'docs.md').Replace('{{DECISIONS}}', ($Decisions -join ', ')).Replace('{{FILES}}', $fileList).Replace('{{NOTE}}', $Note)
        $Id = ($Decisions -join '_')
        $ext = 'md'
    }
}

$outDir = Join-Path $MainRepo 'Build\codex'
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$report = Join-Path $outDir "$stamp-$Task-$Id.$ext"
$log = Join-Path $outDir "$stamp-$Task-$Id.log"
$sessionId = ''
$sessionNote = 'new'
if ($Task -eq 'fix' -and -not $NewSession) {
    $sessionId = Find-SessionId $outDir $Id $workDir
    if ($sessionId) {
        $lastInput = Get-LastInputTokens $sessionId
        if ($lastInput -gt $MaxResumeInput) {
            $sessionNote = "new (last turn of $sessionId had $lastInput input tokens > $MaxResumeInput, D-PH-30)"
            $sessionId = ''
        }
    }
}

if ($DryRun) {
    Write-Output "work dir: $workDir ($branch)"
    Write-Output "model   : $Model ($Effort)"
    Write-Output "session : $(if ($sessionId) { "resume $sessionId" } else { $sessionNote })"
    Write-Output "report  : $report"
    Write-Output '----- prompt -----'
    Write-Output $prompt
    exit 0
}

# Codex is no longer used (D-PH-40). Until the /run-plan runs started before D-PH-40 have ended, answer every
# real call as 'limit reached', so their requirement agents hand the same prompt (-DryRun) to the Claude
# substitutes (D-PH-27, D-PH-28). Delete this script and Tools\codex\ after those runs.
Write-Output "task    : $Task $Id in $workDir ($branch)"
Write-Output 'limit   : reached'
Write-Output 'note    : Codex is not used any more (D-PH-40). Use the Claude implementer / reviewer (.claude/skills/run-plan/).'
exit $LimitExitCode

# No sandbox: inside it Codex runs as another user and NuGet and MSBuild are denied (D-PH-21).
$modelArgs = @('-m', $Model, '-c', "model_reasoning_effort=`"$Effort`"")
foreach ($f in $DisabledFeatures) { $modelArgs += @('--disable', $f) }
function Invoke-Codex([string]$sid) {
    if ($sid) {
        # resume has no -C; the session keeps its own working directory, and we also run from it.
        $codexArgs = @('exec', 'resume', '--dangerously-bypass-approvals-and-sandbox', '-o', $report) + $modelArgs + @($sid, '-')
    } else {
        $codexArgs = @('exec', '--dangerously-bypass-approvals-and-sandbox', '--color', 'never', '-C', $workDir, '-o', $report) + $modelArgs + $schemaArgs + @('-')
    }
    Push-Location -LiteralPath $workDir
    try { $prompt | & codex @codexArgs *> $log } finally { Pop-Location }
    return $LASTEXITCODE
}

$code = Invoke-Codex $sessionId
$limit = Test-UsageLimit $log
if ($sessionId -and -not (Test-Path -LiteralPath $report) -and -not $limit[0]) {
    # The session could not be resumed (deleted, too long, ...). Start a new one once.
    Write-Output "resume of $sessionId failed (exit $code); starting a new session"
    $sessionId = ''
    $code = Invoke-Codex ''
    $limit = Test-UsageLimit $log
}

Write-Output "task    : $Task $Id in $workDir ($branch)"
Write-Output "model   : $Model ($Effort)"
Write-Output "session : $(if ($sessionId) { "resumed $sessionId" } else { $sessionNote })"
Write-Output "exit    : $code"
if ($limit[0]) {
    Write-Output 'limit   : reached'
    if ($limit[1]) { Write-Output "retry   : $($limit[1])" }
}
Write-Output "report  : $report"
Write-Output "log     : $log"
Write-Output '----- report -----'
if (Test-Path -LiteralPath $report) {
    Write-Output ([System.IO.File]::ReadAllText($report, [System.Text.Encoding]::UTF8))
} else {
    Write-Output 'Codex wrote no report. Read the last lines of the log.'
    if ($limit[0]) { exit $LimitExitCode }
    exit 1
}
if ($limit[0]) { exit $LimitExitCode }
exit $code
