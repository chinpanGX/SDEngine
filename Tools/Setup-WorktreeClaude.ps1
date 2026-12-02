# Prepare a worktree so a Claude Code session started in it has its own Serena / clangd.
# ASCII only: Windows PowerShell 5.1 reads a UTF-8 file without BOM as the ANSI code page.
#
#   pwsh -NoProfile -File Tools\Setup-WorktreeClaude.ps1 -Slot <1-4> [-Remove] [-NoCompileCommands]
#
# Adds only git-ignored files, so a worktree with uncommitted changes is safe:
#   .claude\rules (junction to docs\rules), .claude\settings.local.json (copy of main's),
#   .serena\project.yml (main's, with project_name = folder name), compile_commands.json.
# -Remove deletes them again (the .serena folder too, with its cache and memories).
param(
    [Parameter(Mandatory)][ValidateRange(1, 4)][int]$Slot,
    [switch]$Remove,
    [switch]$NoCompileCommands
)

$ErrorActionPreference = 'Stop'
$mainRoot = Split-Path -Parent $PSScriptRoot
$wt = if ($Slot -eq 1) { 'C:\Work\SDEngine-impl' } else { "C:\Work\SDEngine-impl$Slot" }
if (-not (Test-Path -LiteralPath (Join-Path $wt '.git'))) { throw "Worktree $wt is missing. Make it with Use-Worktree.ps1 first." }
$name = Split-Path -Leaf $wt

$rules = Join-Path $wt '.claude\rules'
$local = Join-Path $wt '.claude\settings.local.json'
$serena = Join-Path $wt '.serena'
$cc = Join-Path $wt 'compile_commands.json'

if ($Remove) {
    # Junction: remove the link only, never the docs\rules it points to.
    if (Test-Path -LiteralPath $rules) { (Get-Item -LiteralPath $rules).Delete() }
    foreach ($p in $local, $cc) { if (Test-Path -LiteralPath $p) { Remove-Item -LiteralPath $p -Force } }
    if (Test-Path -LiteralPath $serena) { Remove-Item -LiteralPath $serena -Recurse -Force }
    Write-Output "REMOVED Claude/Serena setup from $wt"
    exit 0
}

if (-not (Test-Path -LiteralPath $rules)) {
    New-Item -ItemType Junction -Path $rules -Target (Join-Path $wt 'docs\rules') | Out-Null
}
Copy-Item -LiteralPath (Join-Path $mainRoot '.claude\settings.local.json') -Destination $local -Force

# Same Serena settings as main; only the name differs so the projects do not collide.
New-Item -ItemType Directory -Force -Path $serena | Out-Null
$yml = Get-Content -LiteralPath (Join-Path $mainRoot '.serena\project.yml') -Raw
$yml = $yml -replace '(?m)^project_name:.*$', "project_name: `"$name`""
[IO.File]::WriteAllText((Join-Path $serena 'project.yml'), $yml)

if (-not $NoCompileCommands) {
    & pwsh -NoProfile -File (Join-Path $wt 'Tools\Gen-CompileCommands.ps1')
    if ($LASTEXITCODE -ne 0) { throw 'Gen-CompileCommands.ps1 failed.' }
}
Write-Output "READY $wt (Serena project '$name'). Start Claude Code in that folder."
