# Finish one group of the implementation plan in a worktree, in one run (/run-plan section 3). ASCII only.
#
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Finish-Group.ps1 -WorkTree <worktree>              all steps
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Finish-Group.ps1 -WorkTree <worktree> -NoMerge     only the review check
#
# Steps:
#   1. Reviews left: IDs with "review wait" lines in main..HEAD and no "review done" line.
#   2. git merge --no-ff <branch> in main (this repository).
# The full tests (Debug, Release, images) do not run here: Tools\Run-ScheduledTests.ps1 runs them on main
# on weekdays at 11:00 and merges the image candidates.
# It does not resolve merge conflicts, ask for image approval, or delete the branch: the caller does those.
#
# Output: one line per step and a last line FINISH <word>.
# Exit code: 0 = merged (or -NoMerge and no review left), 2 = could not start,
#            3 = reviews left, 4 = main refused the merge (uncommitted changes there), 5 = merge conflict (left in progress).
param(
    [Parameter(Mandatory)][string]$WorkTree,
    [string]$Branch = '',
    [switch]$NoMerge
)

$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$OutputEncoding = [System.Text.Encoding]::UTF8

# Japanese text is written with escapes because this file is ASCII only.
$jaReviewWait = "`u{30EC}`u{30D3}`u{30E5}`u{30FC}`u{5F85}`u{3061}"               # review wait
$jaReviewDone = "`u{30EC}`u{30D3}`u{30E5}`u{30FC}`u{6E08}`u{307F}"               # review done
$jaMerged = "`u{3092}`u{30DE}`u{30FC}`u{30B8}`u{3057}`u{305F}"                    # "<branch> was merged"

function Finish([string]$word, [int]$code) { Write-Output "FINISH $word"; exit $code }

$repo = Split-Path -Parent $PSScriptRoot
$WorkTree = (Resolve-Path -LiteralPath $WorkTree).Path
if (-not $Branch) { $Branch = "$(git -C $WorkTree branch --show-current)".Trim() }
if (-not $Branch -or $Branch -eq 'main') { Write-Output "The worktree is not on a group branch: '$Branch'"; Finish 'BAD_START' 2 }
if ("$(git -C $repo branch --show-current)".Trim() -ne 'main') { Write-Output "$repo is not on main."; Finish 'BAD_START' 2 }
$dirty = @(git -C $WorkTree status --porcelain)
if ($dirty.Count -gt 0) { Write-Output "The worktree has uncommitted changes ($($dirty.Count)). Commit or stash them first."; Finish 'BAD_START' 2 }

Write-Output "== 1. reviews left ($Branch)"
$bodies = @(git -C $WorkTree log "main..$Branch" --format=%B)
$wait = @($bodies | Where-Object { $_ -match "^${jaReviewWait}:\s*(.+)$" } | ForEach-Object { $Matches[1] -split '[,\s]+' } | Where-Object { $_ })
$done = @($bodies | Where-Object { $_ -match "^${jaReviewDone}:\s*(.+)$" } | ForEach-Object { $Matches[1] -split '[,\s]+' } | Where-Object { $_ })
$left = @($wait | Where-Object { $_ -notin $done } | Sort-Object -Unique)
if ($left.Count -gt 0) { Write-Output "REVIEW PENDING: $($left -join ',')"; Finish 'REVIEW_PENDING' 3 }
Write-Output 'none'

if ($NoMerge) { Finish 'READY' 0 }

Write-Output "== 2. merge $Branch into main"
$mergeOut = @(git -C $repo merge --no-ff -m "$Branch $jaMerged" $Branch 2>&1 | ForEach-Object { "$_" })
if ($LASTEXITCODE -eq 0) { Write-Output "merged: $(git -C $repo log -1 --format='%h %s')"; Finish 'MERGED' 0 }
$conflicts = @(git -C $repo diff --name-only --diff-filter=U)
if ($conflicts.Count -gt 0) {
    Write-Output "MERGE CONFLICT ($($conflicts.Count) files, merge left in progress):"
    $conflicts | ForEach-Object { Write-Output "  $_" }
    Finish 'MERGE_CONFLICT' 5
}
$mergeOut | Select-Object -First 10 | ForEach-Object { Write-Output $_ }
Finish 'MAIN_BUSY' 4
