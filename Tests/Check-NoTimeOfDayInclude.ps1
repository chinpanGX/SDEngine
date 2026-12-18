# Check that Runtime.exe and EditorLink do not depend on the Time Of Day C++ type.
#   - No file under Runtime/Runtime and Runtime/EditorLink includes Scene/TimeOfDay.h or Scene/TimeOfDaySystem.h
# They read and write the values by type name and field name (Runtime/Scene/NamedFieldAccess.h).
# Run: pwsh -NoProfile -File Tests/Check-NoTimeOfDayInclude.ps1 [-Root <repository root>]
# Exit code: 0 = passed, 1 = an include was found or a folder is missing
param(
    [string]$Root = (Split-Path -Parent $PSScriptRoot)
)

$ErrorActionPreference = 'Stop'
$errors = New-Object System.Collections.Generic.List[string]
$pattern = '^\s*#\s*include\s*["<](\.\./)*(Scene/)?TimeOfDay(System)?\.h[">]'

foreach ($name in 'Runtime/Runtime', 'Runtime/EditorLink') {
    $folder = Join-Path $Root $name
    if (-not (Test-Path -LiteralPath $folder)) {
        $errors.Add("folder not found: $name")
        continue
    }
    $files = @(Get-ChildItem -LiteralPath $folder -Recurse -File | Where-Object { $_.Extension -in '.h', '.cpp' } |
            ForEach-Object { $_.FullName })
    if ($files.Count -eq 0) {
        $errors.Add("no source file: $name")
        continue
    }
    foreach ($m in Select-String -LiteralPath $files -Pattern $pattern -CaseSensitive) {
        $relative = [System.IO.Path]::GetRelativePath($Root, $m.Path).Replace('\', '/')
        $errors.Add("Time Of Day include: ${relative}:$($m.LineNumber): $($m.Line.Trim())")
    }
}

if ($errors.Count -gt 0) {
    foreach ($e in $errors) { Write-Output "[ERROR] $e" }
    exit 1
}
Write-Output "[OK] no time of day include: Runtime/Runtime and Runtime/EditorLink do not include Scene/TimeOfDay.h, Scene/TimeOfDaySystem.h"
