# Run the full tests of main on a schedule, instead of before each group merge. ASCII only.
#
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Run-ScheduledTests.ps1               one run (the scheduled task calls this)
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Run-ScheduledTests.ps1 -Force        run even when main has not moved
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Run-ScheduledTests.ps1 -NoMerge      keep the image candidates on the branch
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Run-ScheduledTests.ps1 -Register     register the task: weekdays at 11:00
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Run-ScheduledTests.ps1 -Unregister   remove the task
#
# One run, in the worktree SDEngine-scheduled next to this repository (branch scheduled-tests, made on the first run):
#   1. Skip when main is at the commit of the last finished run (unless -Force). Nothing is written then.
#   2. Reset the branch to main (the worktree belongs to this script only; Build\ stays) and update the submodules.
#   3. RunTests.bat Debug "" noimages and RunTests.bat Release "" noimages, the per-frame heap allocations
#      (Test-HeapAllocations.ps1, Release), the GPU time of test_sponza at 1080p (Release) against the previous run,
#      Test-Images.ps1 -RefreshCandidates (Debug) and Test-Images.ps1 -Configuration Release (no refresh).
#      All of them run even when one fails.
#      When both RunTests pass, New-EditorPackage.ps1 -NoBuild packs the Release output into Build\dist of this repository.
#      The x64 package (-Platform x64) is made the same way when both x64 RunTests pass.
#      GPU time: FAIL when the frame or a pass is slower than the previous run x scheduled_gpu_time_regression
#      (Tests\tolerances.json). Passes under scheduled_gpu_time_min_ms in the previous run and culled passes are not
#      judged. The first run only records. Not the reference adapter, or exit code 5: SKIP, nothing recorded.
#   4. Commit the image candidates on scheduled-tests and merge the branch into main (git merge --no-ff).
#      A conflict is aborted, so main is never left in a merge. A merge that did not happen is tried again next run.
#   5. Each FAIL gets a task file in main (work, the nested repository) through Tools\Docs\New-Task.ps1, which commits it there,
#      unless an open task with the same name is there.
# Results: <this repository>\Build\scheduled-results.txt (merges tested, FAIL lines, image summary, last line SCHEDULED <word>).
# The task runs in the logged-on session (the GPU and the UI automation need the desktop), so Editor windows open.
# Exit code: 0 = all passed, 1 = a test FAIL, 2 = could not start, 4 = main refused the merge, 5 = merge conflict (aborted).
param(
    [switch]$Force,
    [switch]$NoMerge,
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
    $pwsh = (Get-Command pwsh).Source
    $action = New-ScheduledTaskAction -Execute $pwsh -Argument "-NoProfile -WindowStyle Hidden -File `"$PSCommandPath`"" -WorkingDirectory $repo
    $trigger = New-ScheduledTaskTrigger -Weekly -DaysOfWeek Monday, Tuesday, Wednesday, Thursday, Friday -At '11:00'
    # Interactive: the GPU tests and the UI automation need the logged-on desktop.
    $principal = New-ScheduledTaskPrincipal -UserId "$env:USERDOMAIN\$env:USERNAME" -LogonType Interactive -RunLevel Limited
    # StartWhenAvailable: a run missed while the PC was off or asleep starts at the next chance.
    $settings = New-ScheduledTaskSettingsSet -StartWhenAvailable -MultipleInstances IgnoreNew -ExecutionTimeLimit (New-TimeSpan -Hours 4) -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries
    Register-ScheduledTask -TaskName $taskName -Action $action -Trigger $trigger -Principal $principal -Settings $settings -Force | Out-Null
    Write-Output "registered: $taskName (weekdays 11:00, $PSCommandPath)"
    exit 0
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
    $head = "$(git -C $repo rev-parse main)".Trim()
    $last = if (Test-Path -LiteralPath $lastFile) { "$(Get-Content -LiteralPath $lastFile -Raw)".Trim() } else { '' }
    if ($last -eq $head -and -not $Force) { Write-Output "SKIP: main $($head.Substring(0, 8)) was already tested."; exit 0 }

    Say "SDEngine scheduled tests  $(Get-Date -Format 'yyyy-MM-dd HH:mm')  main $($head.Substring(0, 8))"
    Say '== merges tested'
    $logArgs = if ($last) { @("$last..$head") } else { @('-n', '10', $head) }
    $merges = @(git -C $repo log --first-parent --merges --format='%h %s' @logArgs)
    if ($merges.Count -eq 0) { Say 'none (commits on main only)' } else { $merges | ForEach-Object { Say "  $_" } }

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
    # x64 runs under emulation with the same range. Its output is in Build\x64, and its lines and task names carry " x64".
    $runs = @(
        @{ Config = 'Debug'; Filter = '""'; Platform = 'ARM64' }, @{ Config = 'Release'; Filter = '""'; Platform = 'ARM64' },
        @{ Config = 'Debug'; Filter = '""'; Platform = 'x64' }, @{ Config = 'Release'; Filter = '""'; Platform = 'x64' })
    foreach ($r in $runs) {
        $isX64 = $r.Platform -eq 'x64'
        $r.Label = $r.Config + ($isX64 ? ' x64' : '')
        Say "== 2. RunTests.bat $($r.Config) $($r.Filter) noimages $($r.Platform)"
        & cmd.exe /d /c "cd /d `"$wt`" && Tests\RunTests.bat $($r.Config) $($r.Filter) noimages $($r.Platform) > NUL 2>&1"
        $testFile = Join-Path $wt ($isX64 ? 'Build\x64\test-results.txt' : 'Build\test-results.txt')
        $lines = @(if (Test-Path -LiteralPath $testFile) { Get-Content -LiteralPath $testFile -Encoding utf8 })
        # The next run overwrites test-results.txt: keep a copy per configuration and platform.
        if ($lines.Count -gt 0) { $lines | Set-Content -LiteralPath (Join-Path $wt "Build\test-results-$($r.Label -replace ' ', '-').txt") -Encoding utf8 }
        $lines | Where-Object { $_ -match '^\[FAIL\]|^RESULT' } | ForEach-Object { Say ($isX64 ? "x64 $_" : $_) }
        $lines | Where-Object { $_ -match '^\[FAIL\]\s*(.+)$' } | ForEach-Object { $fails.Add("RunTests $($r.Label): $($Matches[1])") }
        if (-not ($lines -match '^RESULT: PASS') -and -not ($lines -match '^\[FAIL\]')) { $fails.Add("RunTests $($r.Label): no RESULT line") }
    }

    # Package the editor only from a main that passed Debug and Release; the Release run above left bin/Release.
    # One package per platform (ARM64 and x64): a FAIL of the runs of one platform does not stop the other package.
    foreach ($pkg in @(@{ Label = ''; Like = 'RunTests * x64:*'; Not = $true; Args = @() }, @{ Label = ' x64'; Like = 'RunTests * x64:*'; Not = $false; Args = @('-Platform', 'x64') })) {
        $runFails = @($fails | Where-Object { $_ -like 'RunTests *' -and (($_ -like $pkg.Like) -ne $pkg.Not) })
        if ($runFails.Count -gt 0) { Say "== 2. New-EditorPackage.ps1$($pkg.Label) skipped (RunTests failed)"; continue }
        Say "== 2. New-EditorPackage.ps1$($pkg.Label) (Release build from the run above)"
        $pkgArgs = $pkg.Args
        $pkgOut = @(& pwsh -NoProfile -File (Join-Path $wt 'Tools\New-EditorPackage.ps1') -WorkTree $wt @pkgArgs -NoBuild -OutDir (Join-Path $repo 'Build\dist') 2>&1 | ForEach-Object { "$_" })
        $pkgCode = $LASTEXITCODE
        $pkgOut | Where-Object { $_ -match '^(OK|FAIL):' } | ForEach-Object { Say "$($pkg.Label.Trim()) $_".Trim() }
        if ($pkgCode -ne 0) { $fails.Add("Package$($pkg.Label): $(@($pkgOut -match '^FAIL:')[0] ?? "exit code $pkgCode")") }
    }

    Say '== 2. Test-HeapAllocations.ps1 -Configuration Release'
    $heapOut = @(& pwsh -NoProfile -File (Join-Path $wt 'Tools\Test-HeapAllocations.ps1') -Configuration Release -WorkTree $wt 2>&1 | ForEach-Object { "$_" })
    $heapCode = $LASTEXITCODE
    $heapOut | Where-Object { $_ -match '^\[(FAIL|SKIP)\]' } | ForEach-Object { Say $_ }
    $heapOut | Where-Object { $_ -match '^\[FAIL\]\s*(.+)$' } | ForEach-Object { $fails.Add("Heap: $($Matches[1])") }
    if ($heapCode -ne 0 -and -not ($heapOut -match '^\[FAIL\]')) { $fails.Add("Heap: exit code $heapCode") }
    Say "heap: $(@($heapOut -match '^\[PASS\]').Count) PASS"

    Say '== 2. GPU time of test_sponza 1920x1080 (Release) against the previous run'
    $perfDir = Join-Path $wt 'Build\perf'
    $perfNow = Join-Path $perfDir 'scheduled.json'
    $perfPrev = Join-Path $perfDir 'scheduled-previous.json'
    New-Item -ItemType Directory -Force -Path $perfDir | Out-Null
    Remove-Item -LiteralPath $perfNow -Force -ErrorAction SilentlyContinue
    $tol = Get-Content -LiteralPath (Join-Path $wt 'Tests\tolerances.json') -Raw | ConvertFrom-Json
    $limit = [double]$tol.scheduled_gpu_time_regression.value
    $minMs = [double]$tol.scheduled_gpu_time_min_ms.value
    & (Join-Path $wt 'Build\bin\Release\Runtime.exe') --scene test_sponza --resolution 1920x1080 --frames 720 --pass-timings $perfNow *> $null
    $perfCode = $LASTEXITCODE
    $now = if (Test-Path -LiteralPath $perfNow) { Get-Content -LiteralPath $perfNow -Raw | ConvertFrom-Json } else { $null }
    if ($perfCode -eq 5 -or ($now -and "$($now.adapter)" -notmatch 'RTX Spark N1X')) {
        Say "[SKIP] perf - not measured on the reference adapter (exit code $perfCode, adapter $($now.adapter))"
    }
    elseif ($perfCode -ne 0 -or -not $now) { $fails.Add("Perf: test_sponza run - exit code $perfCode") }
    else {
        $now.passes | Where-Object { -not $_.culled } | ForEach-Object { Say ("  {0}: {1:N3} ms" -f $_.name, [double]$_.average_ms) }
        Say ("  frame: {0:N3} ms" -f [double]$now.frame_ms)
        if (-not (Test-Path -LiteralPath $perfPrev)) { Say 'no previous run: recorded only' }
        else {
            $prev = Get-Content -LiteralPath $perfPrev -Raw | ConvertFrom-Json
            $pairs = @(@{ Name = 'frame'; Now = [double]$now.frame_ms; Prev = [double]$prev.frame_ms })
            foreach ($p in $now.passes) {
                $old = $prev.passes | Where-Object { $_.name -eq $p.name } | Select-Object -First 1
                if (-not $old -or $p.culled -or $old.culled -or [double]$old.average_ms -lt $minMs) { continue }
                $pairs += @{ Name = $p.name; Now = [double]$p.average_ms; Prev = [double]$old.average_ms }
            }
            foreach ($x in $pairs) {
                if ($x.Now -gt $x.Prev * $limit) {
                    # The times go after " - " so that the task list keeps one row per pass.
                    $fails.Add(("Perf: {0} - {1:N3} ms > {2:N3} ms x {3}" -f $x.Name, $x.Now, $x.Prev, $limit))
                    Say ("[FAIL] perf {0} - {1:N3} ms > {2:N3} ms x {3}" -f $x.Name, $x.Now, $x.Prev, $limit)
                }
            }
            Say "perf: $($pairs.Count) compared"
        }
        Copy-Item -LiteralPath $perfNow -Destination $perfPrev -Force
    }

    # The candidates come from ARM64 Debug only: the x64 runs compare and never refresh.
    $imageRuns = @(
        @{ Config = 'Debug'; Refresh = $true; Platform = 'ARM64' }, @{ Config = 'Release'; Refresh = $false; Platform = 'ARM64' },
        @{ Config = 'Debug'; Refresh = $false; Platform = 'x64' }, @{ Config = 'Release'; Refresh = $false; Platform = 'x64' })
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
        $imageOut | Where-Object { $_ -match '^\[(FAIL|CHANGED|NEW|STALE)\]|^RESULT|not found|No image' } | ForEach-Object { Say ($isX64 ? "x64 $_" : $_) }
        $imageOut | Where-Object { $_ -match '^\[FAIL\]\s*(.+)$' } | ForEach-Object { $fails.Add("Test-Images $($ir.Label): $($Matches[1])") }
        if ($imageCode -ne 0 -and -not ($imageOut -match '^\[FAIL\]')) { $fails.Add("Test-Images $($ir.Label): exit code $imageCode") }
    }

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
        if ($NoMerge) { Say "not merged (-NoMerge): $branch"; $merged = $false }
        else {
            Say "== 4. merge $branch into main"
            $mergeOut = @(git -C $repo merge --no-ff -m "$branch $jaMerged" $branch 2>&1 | ForEach-Object { "$_" })
            if ($LASTEXITCODE -eq 0) { Say "merged: $(git -C $repo log -1 --format='%h %s')" }
            else {
                $merged = $false
                $conflicts = @(git -C $repo diff --name-only --diff-filter=U)
                if ($conflicts.Count -gt 0) {
                    git -C $repo merge --abort
                    Say "MERGE CONFLICT, aborted ($($conflicts.Count) files): $($conflicts -join ', ')"
                    $code = 5; $word = 'MERGE_CONFLICT'
                }
                else {
                    $mergeOut | Select-Object -First 10 | ForEach-Object { Say $_ }
                    $code = 4; $word = 'MAIN_BUSY'
                }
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
