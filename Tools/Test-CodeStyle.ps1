# Check the mechanical rules of .claude/rules/coding-style.md on the source files git sees as changed.
# ASCII only: Windows PowerShell 5.1 reads a UTF-8 file without BOM as the ANSI code page.
#
#   pwsh -NoProfile -File Tools\Test-CodeStyle.ps1                    check the changed lines of this repository
#   pwsh -NoProfile -File Tools\Test-CodeStyle.ps1 -Root <worktree>   check a worktree with this copy of the script
#   pwsh -NoProfile -File Tools\Test-CodeStyle.ps1 -All               check every line of every tracked file (shows the old debt)
#
# Changed = modified, added, or untracked (against HEAD). Only the added lines are checked, because old code keeps
# its IDs until it is refactored. The whole-file checks (#pragma once, BOM, last newline) run on every changed file.
# Exit code: 0 = no violation, 1 = violations.
param(
    [string]$Root = (Split-Path -Parent $PSScriptRoot),
    [switch]$All
)

$ErrorActionPreference = 'Stop'

$idPattern = '(?<![\w-])(?:D-[A-Z]{2,5}-\d+|N?FR-(?:[A-Z0-9]+-)?\d+)'
$urlPattern = 'https?://'
$markPattern = '\b(?:TODO|FIXME|TBD)\b|\bshortcut:'
$kConstantPattern = '\bk[A-Z][a-z0-9]\w*'
$threadPattern = 'std::j?thread\s*[({]|std::j?thread\s+\w+\s*[({]|<\s*std::j?thread\s*>\s*\('

# Debug Layer messages must be fixed, not hidden: no InfoQueue filter, mute, or message-count limit.
$debugFilterPattern = '\b(?:Push\w*(?:Storage|Retrieval)Filter|Add(?:Storage|Retrieval)FilterEntries|SetMuteDebugOutput|SetMessageCountLimit)\b|\bD3D12_INFO_QUEUE_FILTER\b|\bDXGI_INFO_QUEUE_FILTER\b'

$violations = New-Object System.Collections.Generic.List[string]
function Add-Violation([string]$path, [int]$line, [string]$kind, [string]$text) {
    $shown = $text.Trim()
    if ($shown.Length -gt 100) { $shown = $shown.Substring(0, 100) }
    $violations.Add("${path}:${line}: [$kind] $shown")
}

# Returns the code part and the comment part of one line. String literals are emptied first, so that
# "//" or "#" inside a string does not start a comment.
function Split-CodeAndComment([string]$line, [bool]$isPowerShell) {
    if ($isPowerShell) {
        $s = [regex]::Replace($line, "'[^']*'", "''")
        $s = [regex]::Replace($s, '"(?:`.|[^"`])*"', '""')
        $at = $s.IndexOf('#')
    }
    else {
        $s = [regex]::Replace($line, "'(?:\\.|[^'\\])'", "' '")
        $s = [regex]::Replace($s, '"(?:\\.|[^"\\])*"', '""')
        # A line that starts with "*" is taken as the inside of a block comment.
        if ($s.TrimStart().StartsWith('*')) { return @('', $s) }
        $at = $s.IndexOf('//')
        $block = $s.IndexOf('/*')
        if ($block -ge 0 -and ($at -lt 0 -or $block -lt $at)) { $at = $block }
    }
    if ($at -lt 0) { return @($s, '') }
    return @($s.Substring(0, $at), $s.Substring($at))
}

Push-Location $Root
try {
    # path -> added line numbers. $null means every line.
    $targets = [ordered]@{}
    $isSource = { param($p) $p -match '^(Runtime|Editor|Tests|Tools)/' -and $p -match '\.(h|cpp|cs|hlsl|hlsli|ps1)$' -and $p -notmatch '/(Generated|obj|bin)/' }

    if ($All) {
        foreach ($p in @(& git -c core.quotepath=false ls-files)) {
            if (& $isSource $p) { $targets[$p] = $null }
        }
    }
    else {
        $status = @(& git -c core.quotepath=false status --porcelain=v1 --untracked-files=all)
        if ($LASTEXITCODE -ne 0) { throw 'git status failed.' }
        foreach ($l in $status) {
            if ($l.Length -lt 4) { continue }
            if ($l.Substring(0, 2) -match 'D') { continue }          # deleted
            $p = $l.Substring(3)
            if ($p -match ' -> ') { $p = ($p -split ' -> ')[-1] }    # rename: take the new name
            $p = $p.Trim('"')
            if (-not (& $isSource $p)) { continue }
            if (-not (Test-Path -LiteralPath $p)) { continue }
            if ($l.StartsWith('??')) { $targets[$p] = $null }
            else { $targets[$p] = New-Object System.Collections.Generic.HashSet[int] }
        }

        $current = $null
        $next = 0
        foreach ($l in @(& git -c core.quotepath=false diff -U0 --no-color HEAD)) {
            if ($l.StartsWith('+++ ')) {
                $p = $l.Substring(4) -replace '^b/', ''
                # No if-expression here: an empty set that goes through the pipeline becomes $null.
                $current = $null
                if ($targets.Contains($p)) { $current = $targets[$p] }
            }
            elseif ($l -match '^@@ -\d+(?:,\d+)? \+(\d+)') { $next = [int]$Matches[1] }
            elseif ($l.StartsWith('+') -and $null -ne $current) { [void]$current.Add($next); $next++ }
        }
    }

    foreach ($path in $targets.Keys) {
        $bytes = [System.IO.File]::ReadAllBytes((Join-Path $Root $path))
        if ($bytes.Length -eq 0) { continue }
        if ($bytes.Length -ge 3 -and $bytes[0] -eq 0xEF -and $bytes[1] -eq 0xBB -and $bytes[2] -eq 0xBF) {
            Add-Violation $path 1 'bom' 'the file starts with a UTF-8 BOM'
        }
        $text = [System.Text.Encoding]::UTF8.GetString($bytes)
        $lines = $text -split "`n"
        if ($bytes[$bytes.Length - 1] -ne 0x0A) { Add-Violation $path $lines.Count 'no-final-newline' 'the file does not end with a newline' }

        $isHeader = $path -match '\.h$'
        $isCpp = $path -match '\.(h|cpp)$'
        $isShader = $path -match '\.(hlsl|hlsli)$'
        $isPowerShell = $path -match '\.ps1$'

        # Headers under Runtime/Shaders are shared with HLSL and keep their include guards.
        if ($isHeader -and $path -notmatch '^Runtime/Shaders/') {
            # An #ifndef/#define pair is not reported by itself: it is also how a header presets a macro.
            if ($text -notmatch '(?m)^\s*#pragma once') { Add-Violation $path 1 'no-pragma-once' 'the header has no #pragma once (an include guard does not replace it)' }
        }

        $checkThread = $isCpp -and $path -match '^Runtime/' -and $path -notmatch '^Runtime/Core/Thread\.h$'
        $added = $targets[$path]
        for ($i = 0; $i -lt $lines.Count; $i++) {
            $number = $i + 1
            if ($null -ne $added -and -not $added.Contains($number)) { continue }
            $line = $lines[$i]
            if ($line.EndsWith("`r")) { Add-Violation $path $number 'crlf' 'the line ends with CRLF'; $line = $line.TrimEnd("`r") }

            if ($line -match $idPattern) { Add-Violation $path $number 'id' $line }
            $code, $comment = Split-CodeAndComment $line $isPowerShell
            if ($comment -match $urlPattern) { Add-Violation $path $number 'url-in-comment' $line }
            if ($comment -cmatch $markPattern) { Add-Violation $path $number 'work-mark' $line }
            if (($isCpp -or $isShader) -and $code -cmatch $kConstantPattern) { Add-Violation $path $number 'k-constant' $line }
            if ($isCpp -and $code -cmatch $debugFilterPattern) { Add-Violation $path $number 'debug-layer-filter' $line }
            if ($checkThread -and $code -match $threadPattern) { Add-Violation $path $number 'direct-thread' $line }
        }
    }

    # The line limits of the start-up code belong to the checked tree, so run that tree's copy.
    # A file that is already too long on HEAD is reported only when this change touches it.
    $sizeCheck = Join-Path $Root 'Tests/Check-SourceSize.ps1'
    if (Test-Path -LiteralPath $sizeCheck) {
        foreach ($l in @(& pwsh -NoProfile -File $sizeCheck -Root $Root)) {
            # The label is a file name or a path from the root, and a function line adds ":<line>".
            if ($l -notmatch '^\[ERROR\] (\S+?)(?::\d+)? has') { continue }
            $name = $Matches[1]
            if (@($targets.Keys | Where-Object { $_ -eq $name -or $_.EndsWith("/$name") }).Count -gt 0) { $violations.Add("source-size: $l") }
        }
    }

    if ($violations.Count -gt 0) {
        $violations | ForEach-Object { Write-Host $_ }
        Write-Host "CODE STYLE NG: $($violations.Count) violations ($($targets.Count) files checked)."
        exit 1
    }
    Write-Host "Code style OK ($($targets.Count) files checked)."
    exit 0
}
finally { Pop-Location }
