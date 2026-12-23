# Check source size limits of the Runtime start-up code and the split files.
#   - Runtime/Runtime/main.cpp must be 150 lines or fewer
#   - Every Runtime/Runtime/App/*.cpp must be 400 lines or fewer
#   - Every Runtime/EditorLink/Gizmo*.cpp must be 400 lines or fewer (NFR-14)
#   - Every Runtime/Runtime/CommandLine*.cpp must be 400 lines or fewer, each function 150 lines or fewer,
#     and must not use DebugPanels
#   - Runtime/Runtime/TestScenes.cpp and every Runtime/Runtime/TestScenes/*.cpp must be 400 lines or fewer,
#     each function 150 lines or fewer
#   - Editor/Editor/MainWindow.xaml.cs and every Editor/Editor/Composition/*.cs must be 400 lines or fewer,
#     each function 150 lines or fewer
# Run: pwsh -NoProfile -File Tests/Check-SourceSize.ps1 [-Root <repository root>]
# Exit code: 0 = passed, 1 = a file or a function is too long, or parsing uses DebugPanels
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

# Functions: a line with only "{" at depth 4 or 8 right after a line that ends a parameter list, up to "}" at the same depth
function Add-LongFunctions([string]$path, [string]$label) {
    $lines = [System.IO.File]::ReadAllLines($path)
    for ($i = 1; $i -lt $lines.Count; $i++) {
        if ($lines[$i] -notmatch '^( {4}| {8})\{$') { continue }
        $indent = $Matches[1]
        if ($lines[$i - 1] -notmatch '\)( const| noexcept)*$') { continue }
        $end = [Array]::IndexOf($lines, "$indent}", $i)
        if ($end -lt 0) { continue }
        $n = $end - $i + 1
        if ($n -gt 150) { $errors.Add("${label}:$($i + 1) has a function of $n lines (limit 150)") }
    }
}

# Split files: <folder>, <filter>. Each file 400 lines or fewer, each function 150 lines or fewer
# The leading comma keeps a single entry from being unrolled into two strings
$splitFiles = @(
    , @('Runtime/Runtime', 'CommandLine*.cpp')
    , @('Runtime/RenderPipeline', 'Deferred*.cpp')
    , @('Runtime/Runtime', 'TestScenes.cpp')
    , @('Runtime/Runtime/TestScenes', '*.cpp')
    , @('Editor/Editor', 'MainWindow.xaml.cs')
    , @('Editor/Editor/Composition', '*.cs')
)
foreach ($entry in $splitFiles) {
    foreach ($f in Get-ChildItem -LiteralPath (Join-Path $Root $entry[0]) -Filter $entry[1]) {
        $label = "$($entry[0])/$($f.Name)"
        $n = Get-LineCount $f.FullName
        if ($n -gt 400) { $errors.Add("$label has $n lines (limit 400)") }
        Add-LongFunctions $f.FullName $label
    }
}

# Parsing must only return values: applying --debug-widget belongs to DebugWidgetArguments.cpp
foreach ($f in Get-ChildItem -LiteralPath (Join-Path $Root 'Runtime/Runtime') -Filter 'CommandLine*.cpp') {
    if (Select-String -LiteralPath $f.FullName -Pattern 'DebugPanels' -SimpleMatch -Quiet) {
        $errors.Add("$($f.Name) uses DebugPanels (parsing must not have side effects)")
    }
}

if ($errors.Count -gt 0) {
    foreach ($e in $errors) { Write-Output "[ERROR] $e" }
    exit 1
}
Write-Output "[OK] source size limits: main.cpp $mainLines lines, App/*.cpp <= 400, CommandLine*.cpp <= 400 (functions <= 150, no DebugPanels)"
exit 0
