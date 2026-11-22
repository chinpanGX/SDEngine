# Hand one task to Codex (codex exec) with a fixed prompt, and print only Codex's report (D-PH-21).
# ASCII only: Windows PowerShell 5.1 reads a UTF-8 file without BOM as the ANSI code page.
# The prompts are the templates in Tools\codex\ (Japanese, UTF-8). The roles are in docs/development-rules.md section 3.
#
#   pwsh -NoProfile -File Tools\codex.ps1 impl   -Id FR-RHI-02 [-Note <text>]
#   pwsh -NoProfile -File Tools\codex.ps1 fix    -Id FR-RHI-01 [-Note <text>]   fix the failures of RunTests only
#   pwsh -NoProfile -File Tools\codex.ps1 review -Id FR-RHI-02 [-Base HEAD] [-Verify <path or one line>]
#   pwsh -NoProfile -File Tools\codex.ps1 docs   -Decisions D-ENG-59,D-ENG-60 -Files docs\a.md,docs\b.md [-Note <text>]
#   add -DryRun to print the prompt without running Codex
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
    [string]$Verify = '(not given)',
    [string[]]$Decisions = @(),
    [string[]]$Files = @(),
    [string]$Note = '(none)',
    [string]$WorkTree = 'C:\Work\SDEngine-impl',
    [string]$MainRepo = 'C:\Work\SDEngine',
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
        $prompt = (Get-Template 'review.md').Replace('{{ID}}', $Id).Replace('{{PLAN}}', (Find-PlanFile $workDir $Id)).Replace('{{BASE}}', $Base).Replace('{{VERIFY}}', $Verify)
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

if ($DryRun) {
    Write-Output "work dir: $workDir ($branch)"
    Write-Output "report  : $report"
    Write-Output '----- prompt -----'
    Write-Output $prompt
    exit 0
}

# No sandbox: inside it Codex runs as another user and NuGet and MSBuild are denied (D-PH-21).
$codexArgs = @('exec', '--dangerously-bypass-approvals-and-sandbox', '--color', 'never', '-C', $workDir, '-o', $report) + $schemaArgs + @('-')
$prompt | & codex @codexArgs *> $log
$code = $LASTEXITCODE

Write-Output "task    : $Task $Id in $workDir ($branch)"
Write-Output "exit    : $code"
Write-Output "report  : $report"
Write-Output "log     : $log"
Write-Output '----- report -----'
if (Test-Path -LiteralPath $report) {
    Write-Output ([System.IO.File]::ReadAllText($report, [System.Text.Encoding]::UTF8))
} else {
    Write-Output 'Codex wrote no report. Read the last lines of the log.'
    exit 1
}
exit $code
