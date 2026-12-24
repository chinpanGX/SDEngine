# Run the full tests of main on a schedule, instead of before each group merge. ASCII only.
#
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Run-ScheduledTests.ps1               one run (the workflow .github/workflows/scheduled-tests.yml calls this)
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Run-ScheduledTests.ps1 -Force        run even when main has not moved
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Run-ScheduledTests.ps1 -NoMerge      keep the image candidates on the local branch (no push, no pull request)
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Run-ScheduledTests.ps1 -DryRun       print the commit to test, the RunTests and script test (test edit, test play) commands and the step 4 commands, and stop before step 1
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Run-ScheduledTests.ps1 -Register     no longer registers; prints that the workflow starts the runs, exit code 2
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Run-ScheduledTests.ps1 -Unregister   remove the old Task Scheduler task
#
# One run, in the worktree SDEngine-scheduled next to this repository (branch scheduled-tests, made on the first run):
#   1. Fetch origin and test origin/main (the local main may be behind). Skip with SCHEDULED SKIP when origin/main
#      is at the commit of the last finished run (unless -Force). Nothing is written then, so the last results stay.
#   2. Reset the branch to main (the worktree belongs to this script only; Build\ stays) and update the submodules.
#   3. RunTests.bat Debug "" noimages and RunTests.bat Release "" noimages, and the visual tests:
#      Right after the Debug RunTests, the Debug Editor.Cli.exe test edit and test play run the script tests of the project
#      (the Release RunTests builds the scripts again, so no Debug script DLL is left for the later stages).
#      Test-Images.ps1 -RefreshCandidates (Debug) and Test-Images.ps1 -Configuration Release (no refresh).
#      Test-HeapAllocations.ps1 (Release) counts the per-frame heap allocations of the scenes of the visual items.
#      All of them run even when one fails.
#      When both RunTests pass, New-EditorPackage.ps1 -NoBuild packs the Release output into Build\dist of this repository.
#   4. Commit the image candidates on scheduled-tests, push the branch to origin, open a pull request to main (or use
#      the open one) and merge it with gh pr merge --merge. The local main is not changed; it gets the candidates by
#      a pull. A pull request that could not be merged stays open, and the merge is tried again next run.
#   5. Each FAIL gets a task file in main (work, the nested repository) through Tools\Docs\New-Task.ps1, which commits it there,
#      unless an open task with the same name is there.
# Results: <this repository>\Build\scheduled-results.txt (merges tested, FAIL lines, script-tests result lines, image summary, last line SCHEDULED <word>).
# The self-hosted runner runs in the logged-on session (the GPU and the UI automation need the desktop), so Editor windows open.
# Exit code: 0 = all passed, 1 = a test FAIL, 2 = could not start,
#   4 = the candidates were not merged (push, pull request or merge failed, not a conflict), 5 = merge conflict (pull request left open).
param(
    [switch]$Force,
    [switch]$NoMerge,
    [switch]$DryRun,
    [switch]$Register,
    [switch]$Unregister
)

$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$OutputEncoding = [System.Text.Encoding]::UTF8

# Japanese text is written with escapes because this file is ASCII only.
$jaMerged = "`u{3092}`u{30DE}`u{30FC}`u{30B8}`u{3057}`u{305F}"
$jaCandidates = "`u{5B9A}`u{671F}`u{30C6}`u{30B9}`u{30C8}: `u{753B}`u{50CF}`u{306E}`u{5019}`u{88DC}`u{3092}`u{66F4}`u{65B0}`u{3057}`u{305F}"
$jaFixPrefix = "`u{5B9A}`u{671F}`u{30C6}`u{30B9}`u{30C8}`u{306E} FAIL `u{3092}`u{76F4}`u{3059}: "
$jaSourceOpen = "`u{5B9A}`u{671F}`u{30C6}`u{30B9}`u{30C8}`u{FF08}"
$jaSourceClose = "`u{FF09}"
$jaDetail = "`u{7D50}`u{679C}`u{306F} main `u{306E} Build/scheduled-results.txt"

$taskName = 'SDEngine scheduled tests'
$repo = Split-Path -Parent $PSScriptRoot
$wt = Join-Path (Split-Path -Parent $repo) 'SDEngine-scheduled'
$branch = 'scheduled-tests'

if ($Unregister) {
    Unregister-ScheduledTask -TaskName $taskName -Confirm:$false
    Write-Output "removed: $taskName"
    exit 0
}
if ($Register) {
    # Two starters would run the tests twice on the same GPU, so the task is not registered any more.
    Write-Output "-Register is gone: the scheduled tests moved to the GitHub Actions workflow .github/workflows/scheduled-tests.yml (weekdays 11:00, self-hosted runner). Remove the old task with -Unregister."
    exit 2
}

$resultFile = Join-Path $repo 'Build\scheduled-results.txt'
$lastFile = Join-Path $wt 'Build\scheduled-last.txt'
$report = New-Object System.Collections.Generic.List[string]
function Say([string]$line) { $report.Add($line); Write-Output $line }
function Finish([string]$word, [int]$code) {
    Say "SCHEDULED $word"
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $resultFile) | Out-Null
    $report | Set-Content -LiteralPath $resultFile -Encoding utf8
    exit $code
}

try {
    if ("$(git -C $repo branch --show-current)".Trim() -ne 'main') { Write-Output "$repo is not on main."; exit 2 }
    # The groups are merged on GitHub, so only origin/main is sure to have them; the local main may not be pulled yet.
    $fetchOut = @(git -C $repo fetch -q origin 2>&1 | ForEach-Object { "$_" })
    if ($LASTEXITCODE -ne 0) { Write-Output "git fetch origin failed: $($fetchOut -join ' ')"; exit 2 }
    $head = "$(git -C $repo rev-parse --verify -q origin/main)".Trim()
    if (-not $head) { Write-Output 'origin/main not found.'; exit 2 }
    $last = if (Test-Path -LiteralPath $lastFile) { "$(Get-Content -LiteralPath $lastFile -Raw)".Trim() } else { '' }
    if ($last -eq $head -and -not $Force) { Write-Output "SCHEDULED SKIP: origin/main $($head.Substring(0, 8)) was already tested."; exit 0 }

    Say "SDEngine scheduled tests  $(Get-Date -Format 'yyyy-MM-dd HH:mm')  origin/main $($head.Substring(0, 8))"
    Say '== merges tested'
    $logArgs = if ($last) { @("$last..$head") } else { @('-n', '10', $head) }
    $merges = @(git -C $repo log --first-parent --merges --format='%h %s' @logArgs)
    if ($merges.Count -eq 0) { Say 'none (commits on main only)' } else { $merges | ForEach-Object { Say "  $_" } }
    # No x64 runs: x64 GPU tests under emulation reset the development PC. Add x64 entries here to run it again.
    $runs = @(
        @{ Config = 'Debug'; Filter = '""'; Platform = 'ARM64'; ScriptTests = @('edit', 'play') },
        @{ Config = 'Release'; Filter = '""'; Platform = 'ARM64'; ScriptTests = @() })
    # Not Finish: a dry run must not overwrite the results of the last real run.
    # The tests do not run, so the dry run cannot know whether there are candidates: it prints the steps for candidates.
    $demoProject = Join-Path $wt 'Samples\Demo'
    if ($DryRun) {
        Write-Output "test commit: $head"
        foreach ($r in $runs) {
            Write-Output "== 2. RunTests.bat $($r.Config) $($r.Filter) noimages $($r.Platform)"
            foreach ($mode in $r.ScriptTests) { Write-Output "== 2. Editor.Cli.exe test $mode --project $demoProject" }
        }
        Write-Output "== 4. push origin $branch"
        Write-Output "== 4. gh pr create --base main --head $branch (an open pull request is used instead)"
        Write-Output '== 4. gh pr merge <number> --merge'
        Write-Output 'SCHEDULED DRYRUN'
        exit 0
    }
    . (Join-Path $PSScriptRoot 'ScriptTestReport.ps1')

    Say "== 1. worktree $wt [$branch]"
    if (-not (Test-Path -LiteralPath $wt)) {
        git -C $repo worktree add -q -B $branch $wt $head 2>&1 | Out-Null
        if ($LASTEXITCODE -ne 0) { Say 'git worktree add failed.'; Finish 'BAD_START' 2 }
    }
    git -C $wt reset -q --hard
    git -C $wt clean -q -fd
    git -C $wt checkout -q -B $branch $head
    if ($LASTEXITCODE -ne 0) { Say "git checkout -B $branch failed."; Finish 'BAD_START' 2 }
    $stale = @(git -C $wt submodule status --recursive | Where-Object { $_ -match '^[-+U]' })
    if ($stale.Count -gt 0) {
        git -C $wt submodule update --init --recursive 2>&1 | Out-Null
        if ($LASTEXITCODE -ne 0) { Say 'git submodule update failed.'; Finish 'BAD_START' 2 }
    }
    Say "ready (submodules updated: $($stale.Count))"

    $fails = New-Object System.Collections.Generic.List[string]
    foreach ($r in $runs) {
        $isX64 = $r.Platform -eq 'x64'
        $r.Label = $r.Config + ($isX64 ? ' x64' : '')
        Say "== 2. RunTests.bat $($r.Config) $($r.Filter) noimages $($r.Platform)"
        & cmd.exe /d /c "cd /d `"$wt`" && Tests\RunTests.bat $($r.Config) $($r.Filter) noimages $($r.Platform) > NUL 2>&1"
        $testFile = Join-Path $wt ($isX64 ? 'Build\x64\test-results.txt' : 'Build\test-results.txt')
        $lines = @(if (Test-Path -LiteralPath $testFile) { Get-Content -LiteralPath $testFile -Encoding utf8 })
        # The next run overwrites test-results.txt: keep a copy per configuration and platform.
        if ($lines.Count -gt 0) { $lines | Set-Content -LiteralPath (Join-Path $wt "Build\test-results-$($r.Label -replace ' ', '-').txt") -Encoding utf8 }
        # The next run overwrites test-log.txt too: without a copy, the names and reasons of the failed tests are lost.
        $logFile = Join-Path $wt ($isX64 ? 'Build\x64\test-log.txt' : 'Build\test-log.txt')
        if (Test-Path -LiteralPath $logFile) { Copy-Item -LiteralPath $logFile -Destination (Join-Path $wt "Build\test-log-$($r.Label -replace ' ', '-').txt") -Force }
        $lines | Where-Object { $_ -match '^\[FAIL\]|^RESULT' } | ForEach-Object { Say ($isX64 ? "x64 $_" : $_) }
        $lines | Where-Object { $_ -match '^\[FAIL\]\s*(.+)$' } | ForEach-Object { $fails.Add("RunTests $($r.Label): $($Matches[1])") }
        if (-not ($lines -match '^RESULT: PASS') -and -not ($lines -match '^\[FAIL\]')) { $fails.Add("RunTests $($r.Label): no RESULT line") }
        foreach ($mode in $r.ScriptTests) {
            Say "== 2. Editor.Cli.exe test $mode --project $demoProject"
            $scriptReport = Invoke-ScriptTest -Cli (Join-Path $wt 'Build\bin\Debug\Editor.Cli.exe') -Project $demoProject -Mode $mode
            $scriptReport.Lines | ForEach-Object { Say $_ }
            $scriptReport.Fails | ForEach-Object { $fails.Add($_) }
        }
    }

    # Package the editor only from a main that passed Debug and Release; the Release run above left bin/Release.
    # ARM64 package only (no x64 runs, see above).
    foreach ($pkg in @(@{ Label = ''; Like = 'RunTests * x64:*'; Not = $true; Args = @() })) {
        $runFails = @($fails | Where-Object { $_ -like 'RunTests *' -and (($_ -like $pkg.Like) -ne $pkg.Not) })
        if ($runFails.Count -gt 0) { Say "== 2. New-EditorPackage.ps1$($pkg.Label) skipped (RunTests failed)"; continue }
        Say "== 2. New-EditorPackage.ps1$($pkg.Label) (Release build from the run above)"
        $pkgArgs = $pkg.Args
        $pkgOut = @(& pwsh -NoProfile -File (Join-Path $wt 'Tools\New-EditorPackage.ps1') -WorkTree $wt @pkgArgs -NoBuild -OutDir (Join-Path $repo 'Build\dist') 2>&1 | ForEach-Object { "$_" })
        $pkgCode = $LASTEXITCODE
        $pkgOut | Where-Object { $_ -match '^(OK|FAIL):' } | ForEach-Object { Say "$($pkg.Label.Trim()) $_".Trim() }
        if ($pkgCode -ne 0) { $fails.Add("Package$($pkg.Label): $(@($pkgOut -match '^FAIL:')[0] ?? "exit code $pkgCode")") }
    }

    # The candidates come from ARM64 Debug only. No x64 runs (see the RunTests list).
    $imageRuns = @(
        @{ Config = 'Debug'; Refresh = $true; Platform = 'ARM64' }, @{ Config = 'Release'; Refresh = $false; Platform = 'ARM64' })
    foreach ($ir in $imageRuns) {
        $isX64 = $ir.Platform -eq 'x64'
        $ir.Label = $ir.Config + ($isX64 ? ' x64' : '')
        $imageArgs = @('-NoProfile', '-File', (Join-Path $wt 'Tools\Test-Images.ps1'), '-WorkTree', $wt, '-Configuration', $ir.Config, '-Platform', $ir.Platform)
        if ($ir.Refresh) { $imageArgs += '-RefreshCandidates' }
        Say "== 2. Test-Images.ps1 $($ir.Label)$(if ($ir.Refresh) { ' -RefreshCandidates' })"
        $imageOut = @(& pwsh @imageArgs 2>&1 | ForEach-Object { "$_" })
        $imageCode = $LASTEXITCODE
        $imageFile = Join-Path $wt ($isX64 ? 'Build\x64\image-results.txt' : 'Build\image-results.txt')
        if (Test-Path -LiteralPath $imageFile) { Copy-Item -LiteralPath $imageFile -Destination (Join-Path $wt "Build\image-results-$($ir.Label -replace ' ', '-').txt") -Force }
        $imageOut | Where-Object { $_ -match '^\[(FAIL|CHANGED|NEW|STALE)\]|^RESULT|not found|No visual item' } | ForEach-Object { Say ($isX64 ? "x64 $_" : $_) }
        $imageOut | Where-Object { $_ -match '^\[FAIL\]\s*(.+)$' } | ForEach-Object { $fails.Add("Test-Images $($ir.Label): $($Matches[1])") }
        if ($imageCode -ne 0 -and -not ($imageOut -match '^\[FAIL\]')) { $fails.Add("Test-Images $($ir.Label): exit code $imageCode") }
    }

    # Release only: the count is judged there (the Debug STL allocates checking blocks).
    Say '== 2. Test-HeapAllocations.ps1 -Configuration Release'
    $heapOut = @(& pwsh -NoProfile -File (Join-Path $wt 'Tools\Test-HeapAllocations.ps1') -WorkTree $wt -Configuration Release 2>&1 | ForEach-Object { "$_" })
    $heapCode = $LASTEXITCODE
    $heapOut | Where-Object { $_ -match '^\[FAIL\]|^RESULT|not found|No visual item' } | ForEach-Object { Say $_ }
    $heapOut | Where-Object { $_ -match '^\[FAIL\]\s*(.+)$' } | ForEach-Object { $fails.Add("Test-HeapAllocations Release: $($Matches[1])") }
    if ($heapCode -ne 0 -and -not ($heapOut -match '^\[FAIL\]')) { $fails.Add("Test-HeapAllocations Release: exit code $heapCode") }

    # Release only: a Debug frame time is not a result. RunTests runs with noimages, which skips the variant
    # comparisons, so this judgement is a stage of its own. SKIP (not the reference GPU) is shown, not a failure.
    Say '== 2. Test-AsyncComputePerformance.ps1 -Configuration Release'
    if (Test-Path -LiteralPath (Join-Path $wt 'Build\bin\Release\Runtime.exe')) {
        $asyncOut = @(& pwsh -NoProfile -File (Join-Path $wt 'Tools\Test-AsyncComputePerformance.ps1') -WorkTree $wt -Configuration Release 2>&1 | ForEach-Object { "$_" })
        $asyncCode = $LASTEXITCODE
        $asyncOut | Where-Object { $_ -match '^\[(PASS|FAIL|SKIP)\]|not found' } | ForEach-Object { Say $_ }
        $asyncOut | Where-Object { $_ -match '^\[FAIL\]\s*(.+)$' } | ForEach-Object { $fails.Add("Test-AsyncComputePerformance Release: $($Matches[1])") }
        if ($asyncCode -ne 0 -and -not ($asyncOut -match '^\[FAIL\]')) { $fails.Add("Test-AsyncComputePerformance Release: exit code $asyncCode") }
    }
    else { Say 'skipped: Build\bin\Release\Runtime.exe not found (the Release build failed)' }

    Say '== 3. image candidates'
    $merged = $true
    $code = 0
    $word = 'PASS'
    git -C $wt add -- Tests/Images
    git -C $wt diff --cached --quiet
    if ($LASTEXITCODE -eq 0) { Say 'no change' }
    else {
        git -C $wt commit -q -m $jaCandidates
        if ($LASTEXITCODE -ne 0) { Say 'git commit of the image candidates failed.'; Finish 'BAD_START' 2 }
        Say "committed: $(git -C $wt log -1 --format='%h %s')"
        if ($NoMerge) { Say "not merged (-NoMerge, not pushed): $branch"; $merged = $false }
        else {
            # Every failure here leaves main untouched and is tried again next run; step 5 still runs.
            $merged = $false
            $code = 4; $word = 'MAIN_BUSY'
            # Step 1 rebuilds the branch from origin/main, so a branch left on origin by an unmerged run is not an
            # ancestor and a plain push is refused. Recording it as a parent with -s ours keeps the push a
            # fast-forward (no force push) while the tree stays the fresh candidates of this run.
            $remoteTip = "$(git -C $wt rev-parse --verify -q "refs/remotes/origin/$branch")".Trim()
            $isAncestor = $false
            if ($remoteTip) { git -C $wt merge-base --is-ancestor $remoteTip HEAD; $isAncestor = $LASTEXITCODE -eq 0 }
            $ready = $true
            if ($remoteTip -and -not $isAncestor) {
                $oursOut = @(git -C $wt merge -q -s ours --no-edit -m "$branch $jaMerged" $remoteTip 2>&1 | ForEach-Object { "$_" })
                if ($LASTEXITCODE -ne 0) { $oursOut | Select-Object -First 10 | ForEach-Object { Say $_ }; Say "git merge -s ours origin/$branch failed."; $ready = $false }
            }
            if ($ready) {
                Say "== 4. push origin $branch"
                $pushOut = @(git -C $wt push -q -u origin $branch 2>&1 | ForEach-Object { "$_" })
                if ($LASTEXITCODE -ne 0) { $pushOut | Select-Object -First 10 | ForEach-Object { Say $_ }; Say "git push origin $branch failed."; $ready = $false }
            }
            if ($ready) {
                Push-Location -LiteralPath $wt
                try {
                    Say "== 4. pull request $branch -> main"
                    $number = "$(gh pr list --head $branch --base main --state open --json number --jq '.[0].number' 2>$null)".Trim()
                    if ($LASTEXITCODE -ne 0) { Say 'gh pr list failed.'; $number = ''; $ready = $false }
                    elseif ($number) { Say "open: #$number" }
                    else {
                        # The body goes through a file: cmd wrappers of gh break on new lines and on characters such as & or |.
                        $bodyFile = New-TemporaryFile
                        try {
                            Set-Content -LiteralPath $bodyFile -Value $jaCandidates -Encoding utf8NoBOM
                            $created = @(gh pr create --base main --head $branch --title $branch --body-file $bodyFile.FullName 2>&1 | ForEach-Object { "$_" })
                            $createCode = $LASTEXITCODE
                        }
                        finally { Remove-Item -LiteralPath $bodyFile -Force -ErrorAction SilentlyContinue }
                        $m = [regex]::Match(($created -join "`n"), '/pull/(\d+)')
                        if ($createCode -ne 0 -or -not $m.Success) { $created | Select-Object -First 10 | ForEach-Object { Say $_ }; Say 'gh pr create failed.'; $ready = $false }
                        else { $number = $m.Groups[1].Value; Say "created: #$number" }
                    }
                    if ($ready) {
                        Say "== 4. merge #$number"
                        $mergeOut = @(gh pr merge $number --merge --subject "$branch $jaMerged" 2>&1 | ForEach-Object { "$_" })
                        if ($LASTEXITCODE -eq 0) {
                            $merged = $true; $code = 0; $word = 'PASS'
                            Say "merged: #$number $branch $(git -C $wt log -1 --format='%h %s')"
                        }
                        else {
                            $mergeable = "$(gh pr view $number --json mergeable --jq .mergeable 2>$null)".Trim()
                            if ($mergeable -eq 'CONFLICTING') {
                                Say "MERGE CONFLICT: pull request #$number stays open and is tried again next run."
                                $code = 5; $word = 'MERGE_CONFLICT'
                            }
                            else {
                                $mergeOut | Select-Object -First 10 | ForEach-Object { Say $_ }
                                Say "gh pr merge failed (mergeable: '$mergeable'). Pull request #$number stays open."
                            }
                        }
                    }
                }
                finally { Pop-Location }
            }
        }
    }

    if ($fails.Count -gt 0) {
        Say "== 5. task files ($($fails.Count) FAIL)"
        $source = "$jaSourceOpen$(Get-Date -Format 'yyyy-MM-dd'), $($head.Substring(0, 8))$jaSourceClose"
        foreach ($f in $fails) {
            # Drop the part after " - " (counts and times) so that the same FAIL keeps the same name.
            $name = $jaFixPrefix + ($f -replace ' - .*$', '').Trim()
            # New-Task.ps1 skips a name that is still open, and commits a new task file to work.
            $out = & pwsh -NoProfile -File (Join-Path $repo 'Tools\Docs\New-Task.ps1') -Title $name -Source $source -Note $jaDetail 2>&1
            Say "  $($out -join ' ')"
        }
        if ($code -eq 0) { $code = 1; $word = 'TEST_FAIL' }
    }

    # A merge that did not happen is tried again on the next run, even if main has not moved.
    if ($merged) { Set-Content -LiteralPath $lastFile -Value $head -Encoding utf8 -NoNewline }
    Finish $word $code
}
catch {
    Say "ERROR: $($_.Exception.Message)"
    Finish 'BAD_START' 2
}
