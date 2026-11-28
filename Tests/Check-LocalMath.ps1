# Check that Float3 operations are defined only in Runtime/Core/Math (NFR-13).
#   - No Add/Subtract/Scale/Dot/Length/Normalize/Normalized definition outside Runtime/Core/Math.h and Math.cpp
#   - Exactly one ToVector3(const Float3&) definition in Runtime/
# Limit: a definition whose return type and name are on different lines is not found (.clang-format keeps them on one line).
# Run: pwsh -NoProfile -File Tests/Check-LocalMath.ps1 [-Root <repository root>]
# Exit code: 0 = passed, 1 = a local definition was found
param(
    [string]$Root = (Split-Path -Parent $PSScriptRoot)
)

$ErrorActionPreference = 'Stop'
$errors = New-Object System.Collections.Generic.List[string]

$prefix = '^\s*(\[\[nodiscard\]\]\s+)?((static|inline|constexpr)\s+)*'
$operationPattern = $prefix + '(Float3|float)\s+(Add|Subtract|Scale|Dot|Length|Normalize|Normalized)\s*\('
$toVector3Pattern = $prefix + 'Vector3\s+ToVector3\s*\(\s*const\s+Float3\s*&'

$runtime = Join-Path $Root 'Runtime'
$mathDir = Join-Path $runtime 'Core'
$excluded = @((Join-Path $mathDir 'Math.h'), (Join-Path $mathDir 'Math.cpp'))
$files = @(Get-ChildItem -LiteralPath $runtime -Recurse -File | Where-Object { $_.Extension -in '.h', '.cpp' })

function Format-Match($match) {
    $relative = [System.IO.Path]::GetRelativePath($Root, $match.Path).Replace('\', '/')
    return "${relative}:$($match.LineNumber): $($match.Line.Trim())"
}

$operationFiles = @($files | Where-Object { $_.FullName -notin $excluded } | ForEach-Object { $_.FullName })
if ($operationFiles.Count -gt 0) {
    foreach ($m in Select-String -LiteralPath $operationFiles -Pattern $operationPattern -CaseSensitive) {
        $errors.Add("local Float3 operation: $(Format-Match $m)")
    }
}

$toVector3 = @(Select-String -LiteralPath @($files | ForEach-Object { $_.FullName }) -Pattern $toVector3Pattern -CaseSensitive)
if ($toVector3.Count -ne 1) {
    $errors.Add("ToVector3(const Float3&) has $($toVector3.Count) definitions (expected 1)")
    foreach ($m in $toVector3) { $errors.Add("ToVector3 definition: $(Format-Match $m)") }
}

if ($errors.Count -gt 0) {
    foreach ($e in $errors) { Write-Output "[ERROR] $e" }
    exit 1
}
Write-Output "[OK] local math: Float3 operations only in Runtime/Core/Math, ToVector3(const Float3&) defined once"
exit 0
