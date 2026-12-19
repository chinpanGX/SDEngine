# Reuse the fixed implementation worktrees instead of making new ones (D-PH-43). ASCII only.
#
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Use-Worktree.ps1 -List
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Use-Worktree.ps1 -Slot <1-4> -Branch <impl/NN or impl/NNb> [-NoMergeMain]
#
# Slots: 1 = C:\Work\SDEngine-impl, 2 = C:\Work\SDEngine-impl2, 3 = C:\Work\SDEngine-impl3, 4 = C:\Work\SDEngine-impl4
# (the folder next to the main repository, so the paths follow the main repository if it moves).
#
# -Branch does, in this order:
#   0. git fetch origin. When it fails (no network), a warning is printed and the local origin/main is used.
#   1. The worktree is missing: git worktree add (the only time the submodules are cloned in full).
#   2. The worktree has uncommitted changes: stop with exit 1 and touch nothing (an agent may be working there).
#   3. Switch to the branch: the current one stays, an existing branch is checked out, a new one starts from origin/main.
#   4. git merge origin/main (skip with -NoMergeMain), also right after step 1. A conflict stops with exit 1
#      and leaves the merge for the caller.
#   5. git submodule update only for submodules whose commit differs (fast when nothing changed).
# Commits only on the local main reach the branches after they are pushed to origin.
# Build\ is kept, so the next build is incremental.
param(
    [switch]$List,

    [ValidateRange(1, 4)]
    [int]$Slot,

    [string]$Branch,

    [switch]$NoMergeMain
)

$ErrorActionPreference = 'Stop'
# git and the test results print UTF-8 (Japanese commit subjects).
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$OutputEncoding = [System.Text.Encoding]::UTF8
$mainRoot = Split-Path -Parent $PSScriptRoot
$parent = Split-Path -Parent $mainRoot
$baseName = Split-Path -Leaf $mainRoot

function Get-SlotPath([int]$n) {
    if ($n -eq 1) { return Join-Path $parent "$baseName-impl" }
    return Join-Path $parent "$baseName-impl$n"
}

function Invoke-Git([string]$dir, [string[]]$gitArgs) {
    $out = & git -C $dir @gitArgs 2>&1 | ForEach-Object { "$_" }
    return [pscustomobject]@{ Code = $LASTEXITCODE; Out = $out }
}

if ($List) {
    $merged = (Invoke-Git $mainRoot @('branch', '--merged', 'main', '--format=%(refname:short)')).Out
    foreach ($n in 1..4) {
        $path = Get-SlotPath $n
        if (-not (Test-Path -LiteralPath (Join-Path $path '.git'))) {
            Write-Output ("slot {0}  {1}  (missing)" -f $n, $path)
            continue
        }
        $b = ((Invoke-Git $path @('branch', '--show-current')).Out | Select-Object -First 1)
        $head = ((Invoke-Git $path @('log', '-1', '--format=%h %cd %s', '--date=format:%m-%d %H:%M')).Out | Select-Object -First 1)
        $dirty = @((Invoke-Git $path @('status', '--porcelain')).Out | Where-Object { $_ }).Count
        # Finish-Group.ps1 leaves a detached HEAD after it deletes the merged branch.
        $free = if ($b) { $merged -contains $b } else { (Invoke-Git $path @('merge-base', '--is-ancestor', 'HEAD', 'main')).Code -eq 0 }
        $state = if ($dirty -gt 0) { "busy: $dirty changed" } elseif ($free) { 'free (merged into main)' } else { 'clean' }
        Write-Output ("slot {0}  {1}  [{2}]  {3}  {4}" -f $n, $path, $(if ($b) { $b } else { 'detached' }), $state, $head)
    }
    exit 0
}

if (-not $Slot -or -not $Branch) { throw 'Give -List, or both -Slot and -Branch.' }
$path = Get-SlotPath $Slot

# 0. Start from what origin has, so branches include merged pull requests even when the local main is behind.
$r = Invoke-Git $mainRoot @('fetch', '--quiet', 'origin')
if ($r.Code -ne 0) {
    Write-Output "WARNING: git fetch origin failed. Using the local origin/main:"
    $r.Out | Select-Object -Last 5
}
if ((Invoke-Git $mainRoot @('rev-parse', '--verify', '--quiet', 'refs/remotes/origin/main')).Code -ne 0) {
    Write-Output 'origin/main is missing. Add the origin remote and fetch it first.'
    exit 1
}

# 1. Make the worktree only when it is missing.
if (-not (Test-Path -LiteralPath (Join-Path $path '.git'))) {
    $exists = (Invoke-Git $mainRoot @('rev-parse', '--verify', '--quiet', "refs/heads/$Branch")).Code -eq 0
    $addArgs = if ($exists) { @('worktree', 'add', $path, $Branch) } else { @('worktree', 'add', $path, '-b', $Branch, 'origin/main') }
    $r = Invoke-Git $mainRoot $addArgs
    if ($r.Code -ne 0) { $r.Out; exit 1 }
    $r = Invoke-Git $path @('submodule', 'update', '--init', '--recursive')
    if ($r.Code -ne 0) { $r.Out; exit 1 }
    Write-Output "CREATED $path [$Branch]"
}

# 2. Never touch a worktree with uncommitted changes.
$dirty = @((Invoke-Git $path @('status', '--porcelain')).Out | Where-Object { $_ })
if ($dirty.Count -gt 0) {
    Write-Output "BUSY $path has $($dirty.Count) uncommitted changes. Nothing was changed:"
    $dirty | Select-Object -First 10
    exit 1
}

# 3. Switch to the branch.
$current = ((Invoke-Git $path @('branch', '--show-current')).Out | Select-Object -First 1)
if ($current -ne $Branch) {
    $exists = (Invoke-Git $path @('rev-parse', '--verify', '--quiet', "refs/heads/$Branch")).Code -eq 0
    $swArgs = if ($exists) { @('switch', $Branch) } else { @('switch', '-c', $Branch, 'origin/main') }
    $r = Invoke-Git $path $swArgs
    if ($r.Code -ne 0) { $r.Out; exit 1 }
}

# 4. Bring origin/main in.
if (-not $NoMergeMain) {
    $r = Invoke-Git $path @('merge', '--no-edit', 'origin/main')
    if ($r.Code -ne 0) {
        Write-Output "MERGE CONFLICT in $path while merging origin/main into $Branch. Resolve it there (the merge is left in progress):"
        $r.Out | Select-Object -Last 15
        exit 1
    }
}

# 5. Update only the submodules whose recorded commit differs ('-' = not initialized, '+' = other commit).
$stale = @((Invoke-Git $path @('submodule', 'status', '--recursive')).Out | Where-Object { $_ -match '^[-+U]' })
if ($stale.Count -gt 0) {
    $r = Invoke-Git $path @('submodule', 'update', '--init', '--recursive')
    if ($r.Code -ne 0) { $r.Out; exit 1 }
}

$head = ((Invoke-Git $path @('log', '-1', '--format=%h %s')).Out | Select-Object -First 1)
Write-Output "READY $path [$Branch] $head (submodules updated: $($stale.Count))"
exit 0
