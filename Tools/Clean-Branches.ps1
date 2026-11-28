# Delete local branches already merged into main. ASCII only.
#
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Clean-Branches.ps1          (preview: list only, change nothing)
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Clean-Branches.ps1 -Apply   (delete)
#
# - Deletes only branches merged into main with "git branch -d" (git refuses an unmerged one).
# - Never removes a worktree (D-PH-43 keeps the 4 impl worktrees). A merged branch checked out
#   in any worktree is only listed, and stays.
# - -Apply also runs "git worktree prune" (drops records of worktree folders already gone).
param([switch]$Apply)

$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$OutputEncoding = [System.Text.Encoding]::UTF8

$repo = Split-Path -Parent $PSScriptRoot

$lines = git -C $repo branch --merged main --format='%(refname:short)|%(worktreepath)'
if ($LASTEXITCODE -ne 0) { throw 'git branch --merged main failed' }

$delete = @()
$kept = @()
foreach ($line in $lines) {
    $name, $path = $line -split '\|', 2
    if ($name -eq 'main') { continue }
    if ($path) { $kept += "$name  ($path)" } else { $delete += $name }
}

Write-Output "Merged into main, to delete: $($delete.Count)"
$delete | ForEach-Object { Write-Output "  $_" }
Write-Output "Merged into main, kept (checked out in a worktree): $($kept.Count)"
$kept | ForEach-Object { Write-Output "  $_" }
$prune = git -C $repo worktree prune --dry-run --verbose
Write-Output "Stale worktree records: $(@($prune).Count)"
$prune | ForEach-Object { Write-Output "  $_" }

if (-not $Apply) {
    Write-Output 'Preview only. Run again with -Apply to delete.'
    exit 0
}

foreach ($name in $delete) {
    git -C $repo branch -d $name
    if ($LASTEXITCODE -ne 0) { throw "git branch -d $name failed" }
}
git -C $repo worktree prune --verbose
Write-Output "Deleted $($delete.Count) branch(es)."
