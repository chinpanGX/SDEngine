# Finish one group of the implementation plan in a worktree, in one run (/run-plan section 3). ASCII only.
#
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Finish-Group.ps1 -WorkTree <worktree>              all steps
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Finish-Group.ps1 -WorkTree <worktree> -NoMerge     only the review check
#
# Steps:
#   0. git fetch origin in main (this repository). Stop if local main has commits that origin/main does not have:
#      local main must only follow origin/main, or step 5 can not fast-forward.
#   1. Reviews left: IDs with "review wait" lines in origin/main..<branch> and no "review done" line.
#   2. git push -u origin <branch> from the worktree.
#   3. Use the open pull request of the branch into main, or create one (gh pr create).
#   4. gh pr merge --merge, with the subject "<branch> was merged" in Japanese.
#      Steps 2 to 4 are skipped when origin/main already has the merge commit of the branch tip (a run that stopped in step 5).
#   5. git pull --ff-only origin main in main, then Tools\Docs\Complete-MergedTasks.ps1 for the branch:
#      the post-merge hook can not do it because git pull does not record the branch name.
#      Then Tools\Docs\Complete-MergedPlans.ps1 sets the reviewed requirements of the merge to "verified".
#   6. Delete the branch on origin and locally. The worktree stays, with a detached HEAD, because git can not delete
#      a checked out branch. A failure only prints a warning: the merge is already done.
# The full tests (Debug, Release, images) do not run here: Tools\Run-ScheduledTests.ps1 runs them on main
# on weekdays at 11:00 and merges the image candidates.
# It does not resolve merge conflicts or ask for image approval: the caller does those.
# gh runs in the worktree, so it uses the GitHub repository of the origin remote.
#
# Output: one line per step and a last line FINISH <word>.
# Exit code: 0 = merged (or -NoMerge and no review left),
#            2 = could not start (also: fetch, push or pull request creation failed, or local main has its own commits),
#            3 = reviews left,
#            4 = GitHub refused the merge for a reason other than a conflict, or local main could not fast-forward,
#            5 = merge conflict (the pull request stays open; merge origin/main into the branch and run again).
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

# Runs a native command, returns its output as strings, and prints the first lines when it fails.
# Write-Host, not Write-Output: the callers keep the return value, which must hold only the command output.
function Invoke-Native([scriptblock]$command) {
    $out = @(& $command 2>&1 | ForEach-Object { "$_" })
    $script:nativeCode = $LASTEXITCODE
    if ($script:nativeCode -ne 0) { $out | Select-Object -First 10 | ForEach-Object { Write-Host "  $_" } }
    $out
}

$repo = Split-Path -Parent $PSScriptRoot
$WorkTree = (Resolve-Path -LiteralPath $WorkTree).Path
if (-not $Branch) { $Branch = "$(git -C $WorkTree branch --show-current)".Trim() }
if (-not $Branch -or $Branch -eq 'main') { Write-Output "The worktree is not on a group branch: '$Branch'"; Finish 'BAD_START' 2 }
if ("$(git -C $repo branch --show-current)".Trim() -ne 'main') { Write-Output "$repo is not on main."; Finish 'BAD_START' 2 }
$dirty = @(git -C $WorkTree status --porcelain)
if ($dirty.Count -gt 0) { Write-Output "The worktree has uncommitted changes ($($dirty.Count)). Commit or stash them first."; Finish 'BAD_START' 2 }

Write-Output '== 0. fetch origin'
$null = Invoke-Native { git -C $repo fetch origin }
if ($nativeCode -ne 0) { Write-Output 'git fetch origin failed.'; Finish 'BAD_START' 2 }

# origin/main, not local main: local main may be behind, and the branch may already contain newer origin/main.
Write-Output "== 1. reviews left ($Branch)"
$bodies = @(git -C $WorkTree log "origin/main..$Branch" --format=%B)
$wait = @($bodies | Where-Object { $_ -match "^${jaReviewWait}:\s*(.+)$" } | ForEach-Object { $Matches[1] -split '[,\s]+' } | Where-Object { $_ })
$done = @($bodies | Where-Object { $_ -match "^${jaReviewDone}:\s*(.+)$" } | ForEach-Object { $Matches[1] -split '[,\s]+' } | Where-Object { $_ })
$left = @($wait | Where-Object { $_ -notin $done } | Sort-Object -Unique)
if ($left.Count -gt 0) { Write-Output "REVIEW PENDING: $($left -join ',')"; Finish 'REVIEW_PENDING' 3 }
Write-Output 'none'

if ($NoMerge) { Finish 'READY' 0 }

$localOnly = @(git -C $repo log --format='%h %s' 'origin/main..main')
if ($localOnly.Count -gt 0) {
    Write-Output "Local main has $($localOnly.Count) commits that origin/main does not have. Move them to a branch first:"
    $localOnly | Select-Object -First 10 | ForEach-Object { Write-Output "  $_" }
    Finish 'BAD_START' 2
}

# A run that merged on origin but stopped in step 5 must be able to run again: the pull request is closed,
# so steps 2 to 4 would try to create one with no commits and fail.
# Being an ancestor of origin/main is not enough: a branch with no commits of its own is one too, and it
# was never merged. Only a merge commit on origin/main whose second parent is the branch tip counts.
$tip = "$(git -C $repo rev-parse $Branch)".Trim()
$mergedTips = @(git -C $repo log origin/main --first-parent --merges --format=%P | ForEach-Object { ($_ -split ' ')[1] })
if ($tip -and $tip -in $mergedTips) {
    Write-Output "== 2-4. skipped: origin/main already has the merge of $Branch"
}
else {
    Write-Output "== 2. push $Branch"
    $null = Invoke-Native { git -C $WorkTree push -u origin $Branch }
    if ($nativeCode -ne 0) { Write-Output "git push origin $Branch failed."; Finish 'BAD_START' 2 }

    Push-Location -LiteralPath $WorkTree
    try {
        Write-Output "== 3. pull request $Branch -> main"
        $number = "$(Invoke-Native { gh pr list --head $Branch --base main --state open --json number --jq '.[0].number' })".Trim()
        if ($nativeCode -ne 0) { Write-Output 'gh pr list failed.'; Finish 'BAD_START' 2 }
        if ($number) {
            Write-Output "open: #$number"
        }
        else {
            # The body goes through a file: cmd wrappers of gh break on new lines and on characters such as & or |.
            $bodyFile = New-TemporaryFile
            try {
                $subjects = @(git -C $WorkTree log --reverse --format='- %s' "origin/main..$Branch")
                Set-Content -LiteralPath $bodyFile -Value $subjects -Encoding utf8NoBOM
                $created = Invoke-Native { gh pr create --base main --head $Branch --title $Branch --body-file $bodyFile.FullName }
            }
            finally { Remove-Item -LiteralPath $bodyFile -Force -ErrorAction SilentlyContinue }
            if ($nativeCode -ne 0) { Write-Output 'gh pr create failed.'; Finish 'BAD_START' 2 }
            $m = [regex]::Match(($created -join "`n"), '/pull/(\d+)')
            if (-not $m.Success) { Write-Output "gh pr create did not print the pull request URL: $($created -join ' ')"; Finish 'BAD_START' 2 }
            $number = $m.Groups[1].Value
            Write-Output "created: #$number"
        }

        Write-Output "== 4. merge #$number"
        $null = Invoke-Native { gh pr merge $number --merge --subject "$Branch $jaMerged" }
        if ($nativeCode -ne 0) {
            $mergeable = "$(gh pr view $number --json mergeable --jq .mergeable 2>$null)".Trim()
            if ($mergeable -eq 'CONFLICTING') {
                Write-Output "MERGE CONFLICT: pull request #$number stays open. Merge origin/main into $Branch, push it, and run again."
                Finish 'MERGE_CONFLICT' 5
            }
            Write-Output "gh pr merge failed (mergeable: '$mergeable')."
            Finish 'MAIN_BUSY' 4
        }
    }
    finally { Pop-Location }
}

Write-Output '== 5. fast-forward local main'
$null = Invoke-Native { git -C $repo pull --ff-only origin main }
if ($nativeCode -ne 0) { Write-Output "Merged on origin, but local main did not fast-forward. Clear what blocks git pull --ff-only origin main in $repo and run again."; Finish 'MAIN_BUSY' 4 }
$mergeCommit = "$(git -C $repo rev-parse HEAD)".Trim()
Write-Output "merged: $(git -C $repo log -1 --format='%h %s')"

$tasks = Join-Path $repo 'Tools/Docs/Complete-MergedTasks.ps1'
if (Test-Path -LiteralPath $tasks) {
    # A task failure does not undo the merge, so it only prints the output, as the post-merge hook does.
    Push-Location -LiteralPath $repo
    try { $null = Invoke-Native { pwsh -NoProfile -File $tasks -Branch $Branch -Commit $mergeCommit } }
    finally { Pop-Location }
    if ($nativeCode -ne 0) { Write-Output "Complete-MergedTasks.ps1 failed. Run it by hand with -Branch $Branch -Commit $mergeCommit." }
}

# Set the reviewed requirements of this merge to "verified". The merge commit is found by its second parent, not by HEAD:
# HEAD can already be a later merge when this run only repeats step 5.
$merge = git -C $repo log origin/main --first-parent --merges --format='%H %P' | Where-Object { ($_ -split ' ')[2] -eq $tip } | Select-Object -First 1
$plans = Join-Path $repo 'Tools/Docs/Complete-MergedPlans.ps1'
if ($merge -and (Test-Path -LiteralPath $plans)) {
    $m = ($merge -split ' ')[0]
    $ids = @(git -C $repo log "$m^1..$m^2" --format=%B | Where-Object { $_ -match "^${jaReviewDone}:\s*(.+)$" } | ForEach-Object { $Matches[1] -split '[,\s]+' } | Where-Object { $_ } | Sort-Object -Unique)
    if ($ids.Count -gt 0) {
        Invoke-Native { pwsh -NoProfile -File $plans -Id ($ids -join ',') }
        if ($nativeCode -ne 0) { Write-Output "WARNING: Complete-MergedPlans.ps1 failed. Run it by hand with -Id $($ids -join ',')." }
    }
}

Write-Output "== 6. delete $Branch"
$onOrigin = @(Invoke-Native { git -C $repo ls-remote --heads origin "refs/heads/$Branch" })
if ($nativeCode -ne 0) { Write-Output "WARNING: could not read origin. $Branch may still be there." }
elseif ($onOrigin.Count -gt 0) {
    # The lease keeps the branch when someone pushed to it after the merge.
    $null = Invoke-Native { git -C $repo push "--force-with-lease=refs/heads/${Branch}:$tip" origin ":refs/heads/$Branch" }
    if ($nativeCode -ne 0) { Write-Output "WARNING: $Branch was not deleted on origin." }
}
if ("$(git -C $WorkTree branch --show-current)".Trim() -eq $Branch) { $null = Invoke-Native { git -C $WorkTree switch --detach } }
$null = Invoke-Native { git -C $repo branch -d $Branch }
if ($nativeCode -ne 0) { Write-Output "WARNING: the local branch $Branch was not deleted." }
Finish 'MERGED' 0
