# Mechanical git steps of the sd-requirement workflow, run by the sd-ops agent in one call each. ASCII only.
#
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Invoke-RequirementOps.ps1 -WorkTree <worktree> -Action <action> [...]
#
# Actions and output (stdout):
#   snapshot                        HASH=<40 hex>: a stash commit of the working tree, new files included, or HEAD when clean.
#                                   Stages every change; the files themselves do not change.
#   changed -Since <hash>           files changed since <hash> plus untracked files, one per line
#   start -Id <ID>                  dirty=<lines of git status --porcelain> brief=<True|False: Build\brief\<ID>.md exists> easy=<True|False: the brief says difficulty easy>
#   find-commits -Id <A,B,...>      "<ID> <short hash>" per ID: the newest commit in main..HEAD with a "review wait: <ID>" line,
#                                   or "<ID> nashi" (written in Japanese) when there is none
#   commit -MessageFile <path> [-AllowEmpty]
#                                   git add -A, git commit -F <path>, removes <path>, prints the short hash of HEAD
# Git output is captured here, so the caller does not need to work around hooks that shorten git output.
# Exit code: 0 = done, 1 = a git command failed (its output is printed), 2 = bad arguments.
param(
    [Parameter(Mandatory)][string]$WorkTree,
    [Parameter(Mandatory)][ValidateSet('snapshot', 'changed', 'start', 'find-commits', 'commit')][string]$Action,
    [string]$Since = '',
    [string]$Id = '',
    [string]$MessageFile = '',
    [switch]$AllowEmpty
)

$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$OutputEncoding = [System.Text.Encoding]::UTF8

# Japanese text is written with escapes because this file is ASCII only.
$jaReviewWait = "`u{30EC}`u{30D3}`u{30E5}`u{30FC}`u{5F85}`u{3061}"   # review wait
$jaNone = "`u{306A}`u{3057}"                                         # none

# Writes to the console directly, because Write-Output inside a captured call would be lost.
function Stop-Ops([string]$message, [int]$code) { [Console]::Out.WriteLine($message); exit $code }

# Runs git in the worktree and returns its stdout lines; stops with exit code 1 when git fails.
function Invoke-Git {
    # Another git process (a status from an editor or a watcher) can hold index.lock for a moment. Git changes nothing
    # when it cannot take the lock, so the same call is repeated for about 10 seconds. The lock file is never removed
    # here, because its owner may still be writing the index.
    for ($try = 1; ; $try++) {
        $out = @(& git -c core.quotepath=false -C $WorkTree @args 2>&1)
        if ($LASTEXITCODE -eq 0) { break }
        if ($try -ge 40 -or ($out -join "`n") -notmatch 'index\.lock') { Stop-Ops ("git $($args -join ' ') failed:`n" + ($out -join "`n")) 1 }
        Start-Sleep -Milliseconds 250
    }
    # Warnings on stderr (line endings and the like) are not part of the answer.
    return $out | Where-Object { $_ -isnot [System.Management.Automation.ErrorRecord] } | ForEach-Object { "$_" }
}

if (-not (Test-Path -LiteralPath $WorkTree -PathType Container)) { Stop-Ops "No worktree: $WorkTree" 2 }
$WorkTree = (Resolve-Path -LiteralPath $WorkTree).Path

switch ($Action) {
    'snapshot' {
        # git stash create fails on entries left by git add -N, and it leaves untracked files out.
        Invoke-Git add -A | Out-Null
        $hash = "$(Invoke-Git stash create)".Trim()
        if (-not $hash) { $hash = "$(Invoke-Git rev-parse HEAD)".Trim() }
        Write-Output "HASH=$hash"
    }
    'changed' {
        if (-not $Since) { Stop-Ops '-Since is required.' 2 }
        $files = @(Invoke-Git diff --name-only $Since) + @(Invoke-Git ls-files --others --exclude-standard)
        $files | Where-Object { "$_".Trim() } | Sort-Object -Unique | ForEach-Object { Write-Output $_ }
    }
    'start' {
        if (-not $Id) { Stop-Ops '-Id is required.' 2 }
        $dirty = @(Invoke-Git status --porcelain | Where-Object { "$_".Trim() }).Count
        $briefPath = Join-Path $WorkTree "Build\brief\$Id.md"
        $brief = Test-Path -LiteralPath $briefPath
        # The brief has the line "<nan-i-do>: <i>" (U+96E3 U+6613 U+5EA6: U+6613) when it is easy.
        $easy = $brief -and ((Get-Content -LiteralPath $briefPath -Raw -Encoding utf8) -match '(?m)^\u96e3\u6613\u5ea6: \u6613\s*$')
        Write-Output "dirty=$dirty brief=$brief easy=$easy"
    }
    'find-commits' {
        $ids = @($Id -split '[,\s]+' | Where-Object { $_ })
        if (-not $ids.Count) { Stop-Ops '-Id is required.' 2 }
        foreach ($one in $ids) {
            $hash = "$(Invoke-Git log main..HEAD "--grep=^$jaReviewWait`: $one`$" --format=%h -1)".Trim()
            Write-Output "$one $(if ($hash) { $hash } else { $jaNone })"
        }
    }
    'commit' {
        if (-not $MessageFile) { Stop-Ops '-MessageFile is required.' 2 }
        if (-not (Test-Path -LiteralPath $MessageFile -PathType Leaf)) { Stop-Ops "No message file: $MessageFile" 2 }
        $MessageFile = (Resolve-Path -LiteralPath $MessageFile).Path
        Invoke-Git add -A | Out-Null
        $commitArgs = @('commit', '-F', $MessageFile)
        if ($AllowEmpty) { $commitArgs += '--allow-empty' }
        Invoke-Git @commitArgs | Out-Null
        # A stale message file would make the next caller commit an old message, so it goes once it is used.
        Remove-Item -LiteralPath $MessageFile -Force
        Write-Output "$(Invoke-Git rev-parse --short HEAD)".Trim()
    }
}
exit 0
