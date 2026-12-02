# Finish one group of the implementation plan in a worktree, in one run (/run-plan section 3). ASCII only.
#
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Finish-Group.ps1 -WorkTree <worktree>              all steps
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Finish-Group.ps1 -WorkTree <worktree> -NoMerge     stop before the merge
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Finish-Group.ps1 -WorkTree <worktree> -SkipTests   only the merge (after a narrowed re-run)
#
# Steps:
#   1. Reviews left: IDs with "review wait" lines in main..HEAD and no "review done" line.
#   2. RunTests.bat Debug "" noimages, RunTests.bat Release none noimages, Test-Images.ps1 -RefreshCandidates.
#      All three run even when one fails, so that one fix round sees every failure.
#   3. Commit the image candidates and the manifest that Test-Images wrote, on the worktree branch.
#   4. git merge --no-ff <branch> in main (this repository).
# It runs for a long time (the full image test alone takes about 15 minutes): start it in the background.
# It does not resolve merge conflicts, ask for image approval, or delete the branch: the caller does those.
#
# Output: one line per step, the result lines of each run, and a last line FINISH <word>.
# Exit code: 0 = merged (or -NoMerge and all passed), 1 = a test FAIL, 2 = could not start,
#            3 = reviews left, 4 = main refused the merge (uncommitted changes there), 5 = merge conflict (left in progress).
param(
    [Parameter(Mandatory)][string]$WorkTree,
    [string]$Branch = '',
    [switch]$NoMerge,
    [switch]$SkipTests
)

$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$OutputEncoding = [System.Text.Encoding]::UTF8

# Japanese text is written with escapes because this file is ASCII only.
$jaReviewWait = "`u{30EC}`u{30D3}`u{30E5}`u{30FC}`u{5F85}`u{3061}"               # review wait
$jaReviewDone = "`u{30EC}`u{30D3}`u{30E5}`u{30FC}`u{6E08}`u{307F}"               # review done
$jaMerged = "`u{3092}`u{30DE}`u{30FC}`u{30B8}`u{3057}`u{305F}"                    # "<branch> was merged"
$jaCandidates = "`u{753B}`u{50CF}`u{306E}`u{5019}`u{88DC}`u{3092}`u{66F4}`u{65B0}`u{3057}`u{305F}"  # image candidates updated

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

if (-not $SkipTests) {
    $failed = New-Object System.Collections.Generic.List[string]
    $runs = @(@{ Config = 'Debug'; Filter = '""' }, @{ Config = 'Release'; Filter = 'none' })
    foreach ($r in $runs) {
        Write-Output "== 2. RunTests.bat $($r.Config) $($r.Filter) noimages"
        & cmd.exe /d /c "cd /d `"$WorkTree`" && Tests\RunTests.bat $($r.Config) $($r.Filter) noimages > NUL 2>&1"
        $resultFile = Join-Path $WorkTree 'Build\test-results.txt'
        $lines = @(if (Test-Path -LiteralPath $resultFile) { Get-Content -LiteralPath $resultFile -Encoding utf8 })
        # The next run overwrites test-results.txt: keep a copy per configuration.
        if ($lines.Count -gt 0) { $lines | Set-Content -LiteralPath (Join-Path $WorkTree "Build\test-results-$($r.Config).txt") -Encoding utf8 }
        $lines | Where-Object { $_ -match '^\[FAIL\]|^RESULT' } | ForEach-Object { Write-Output $_ }
        if (-not ($lines -match '^RESULT: PASS')) { $failed.Add("RunTests $($r.Config)") }
    }

    Write-Output '== 2. Test-Images.ps1 -RefreshCandidates'
    $imageOut = @(& pwsh -NoProfile -File (Join-Path $PSScriptRoot 'Test-Images.ps1') -WorkTree $WorkTree -RefreshCandidates)
    if ($LASTEXITCODE -ne 0) { $failed.Add('Test-Images') }
    $imageOut | Where-Object { $_ -match '^\[(FAIL|CHANGED|NEW|STALE)\]|^RESULT|not found|No image' } | ForEach-Object { Write-Output $_ }

    if ($failed.Count -gt 0) { Write-Output "FAILED: $($failed -join ', ') (details: Build\test-log.txt, Build\image-log.txt)"; Finish 'TEST_FAIL' 1 }

    Write-Output '== 3. image candidates'
    git -C $WorkTree add -- Tests/Images
    git -C $WorkTree diff --cached --quiet
    if ($LASTEXITCODE -ne 0) {
        git -C $WorkTree commit -q -m $jaCandidates
        if ($LASTEXITCODE -ne 0) { Write-Output 'git commit of the image candidates failed.'; Finish 'BAD_START' 2 }
        Write-Output "committed: $(git -C $WorkTree log -1 --format='%h %s')"
    }
    else { Write-Output 'no change' }
}

if ($NoMerge) { Finish 'READY' 0 }

Write-Output "== 4. merge $Branch into main"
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
