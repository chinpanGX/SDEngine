# Watch the implementation worktrees for the /run-plan orchestrator, for the Monitor tool (D-PH-46). ASCII only.
#
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Watch-Worktrees.ps1 [-Minutes 29] [-StallMinutes 20]
#
# Why: polling every 10 minutes spent an orchestrator turn each time on a large context. This script prints a line
# only when something needs the orchestrator, and exits after -Minutes (Monitor stops at 30 minutes; re-arm it).
#
# Lines (one event each):
#   COMMIT  slot <n> [<branch>] <hash> <subject>     a new commit in that worktree
#   STALL   slot <n> [<branch>] no change for <m> min  uncommitted changes, but no file or commit change for -StallMinutes
#   END     <one status word per slot>               the watch ended (re-arm Monitor)
param(
    [ValidateRange(1, 29)]
    [int]$Minutes = 29,

    [ValidateRange(1, 120)]
    [int]$StallMinutes = 20,

    [ValidateRange(10, 300)]
    [int]$IntervalSeconds = 60
)

$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$mainRoot = Split-Path -Parent $PSScriptRoot
$parent = Split-Path -Parent $mainRoot
$baseName = Split-Path -Leaf $mainRoot

function Get-SlotPath([int]$n) {
    if ($n -eq 1) { return Join-Path $parent "$baseName-impl" }
    return Join-Path $parent "$baseName-impl$n"
}

function Write-Event([string]$text) {
    [Console]::Out.WriteLine($text)
    [Console]::Out.Flush()
}

# Signature of one worktree: HEAD, the status lines, and the newest write time of the changed files.
function Get-SlotState([string]$path) {
    if (-not (Test-Path -LiteralPath (Join-Path $path '.git'))) { return $null }
    $head = (& git -C $path rev-parse --short HEAD 2>$null)
    $branch = (& git -C $path branch --show-current 2>$null)
    # A plain git status takes index.lock to refresh the index, and a commit in that worktree fails while it is held.
    $status = @(& git --no-optional-locks -C $path status --porcelain 2>$null)
    $newest = 0
    foreach ($line in $status) {
        if ($line.Length -lt 4) { continue }
        $file = Join-Path $path ($line.Substring(3).Trim('"'))
        if (Test-Path -LiteralPath $file -PathType Leaf) {
            $t = (Get-Item -LiteralPath $file).LastWriteTimeUtc.Ticks
            if ($t -gt $newest) { $newest = $t }
        }
    }
    return [pscustomobject]@{
        Head      = $head
        Branch    = $branch
        Dirty     = $status.Count
        Signature = "$head|$($status -join ';')|$newest"
    }
}

$slots = 1..4
$last = @{}
$changedAt = @{}
$stallSent = @{}
foreach ($n in $slots) {
    $last[$n] = Get-SlotState (Get-SlotPath $n)
    $changedAt[$n] = Get-Date
    $stallSent[$n] = $false
}

$end = (Get-Date).AddMinutes($Minutes)
while ((Get-Date) -lt $end) {
    Start-Sleep -Seconds $IntervalSeconds
    foreach ($n in $slots) {
        $path = Get-SlotPath $n
        $now = Get-SlotState $path
        $before = $last[$n]
        if (-not $now) { continue }
        if ($before -and $now.Head -ne $before.Head) {
            $subject = (& git -C $path log -1 --format=%s 2>$null)
            Write-Event ("COMMIT  slot {0} [{1}] {2} {3}" -f $n, $now.Branch, $now.Head, $subject)
        }
        if (-not $before -or $now.Signature -ne $before.Signature) {
            $changedAt[$n] = Get-Date
            $stallSent[$n] = $false
        } elseif ($now.Dirty -gt 0 -and -not $stallSent[$n]) {
            $idle = [int]((Get-Date) - $changedAt[$n]).TotalMinutes
            if ($idle -ge $StallMinutes) {
                Write-Event ("STALL   slot {0} [{1}] no change for {2} min ({3} changed files)" -f $n, $now.Branch, $idle, $now.Dirty)
                $stallSent[$n] = $true
            }
        }
        $last[$n] = $now
    }
}

$summary = foreach ($n in $slots) {
    $s = $last[$n]
    if (-not $s) { "slot$($n)=missing" } elseif ($s.Dirty -gt 0) { "slot$($n)=busy" } else { "slot$($n)=clean" }
}
Write-Event ("END     " + ($summary -join ' ') + "  (re-arm the Monitor)")
