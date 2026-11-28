# Check source size limits of the Runtime start-up code (NFR-12).
#   - Runtime/Runtime/main.cpp must be 150 lines or fewer
#   - Every Runtime/Runtime/App/*.cpp must be 400 lines or fewer
#   - Every Runtime/EditorLink/Gizmo*.cpp must be 400 lines or fewer (NFR-14)
# Run: pwsh -NoProfile -File Tests/Check-SourceSize.ps1 [-Root <repository root>]
# Exit code: 0 = passed, 1 = a file is too long
param(
    [string]$Root = (Split-Path -Parent $PSScriptRoot)
)

$ErrorActionPreference = 'Stop'
$errors = New-Object System.Collections.Generic.List[string]

function Get-LineCount([string]$path) {
    return @([System.IO.File]::ReadAllLines($path)).Count
}

$main = Join-Path $Root 'Runtime/Runtime/main.cpp'
$mainLines = Get-LineCount $main
if ($mainLines -gt 150) { $errors.Add("main.cpp has $mainLines lines (limit 150)") }

$appDir = Join-Path $Root 'Runtime/Runtime/App'
if (Test-Path -LiteralPath $appDir) {
    foreach ($f in Get-ChildItem -LiteralPath $appDir -Filter '*.cpp') {
        $n = Get-LineCount $f.FullName
        if ($n -gt 400) { $errors.Add("App/$($f.Name) has $n lines (limit 400)") }
    }
}

$editorLink = Join-Path $Root 'Runtime/EditorLink'
foreach ($f in Get-ChildItem -LiteralPath $editorLink -Filter 'Gizmo*.cpp') {
    $n = Get-LineCount $f.FullName
    if ($n -gt 400) { $errors.Add("EditorLink/$($f.Name) has $n lines (limit 400)") }
}

if ($errors.Count -gt 0) {
    foreach ($e in $errors) { Write-Output "[ERROR] $e" }
    exit 1
}
Write-Output "[OK] source size limits: main.cpp $mainLines lines, App/*.cpp <= 400"
exit 0
