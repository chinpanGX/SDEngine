# Check that only the .cpp files of Runtime/Physics include the Jolt Physics headers.
#   - No .h, .hpp, .inl, .cpp under Runtime, Editor, Tests, Samples includes a Jolt/ header,
#     except the .cpp files directly under Runtime/Physics
#   - At least one .cpp under Runtime/Physics includes a Jolt/ header (the check must not become empty)
# The editor package ships every .h under Runtime/, so a public header must not need the Jolt headers.
# Run: pwsh -NoProfile -File Tests/Check-JoltInclude.ps1 [-Root <repository root>]
# Exit code: 0 = passed, 1 = an include was found, or no include was found under Runtime/Physics
param(
    [string]$Root = (Split-Path -Parent $PSScriptRoot)
)

$ErrorActionPreference = 'Stop'
$errors = New-Object System.Collections.Generic.List[string]
$pattern = '^\s*#\s*include\s*["<]([^">]*/)?Jolt/'
$allowedCount = 0

foreach ($name in 'Runtime', 'Editor', 'Tests', 'Samples') {
    $folder = Join-Path $Root $name
    if (-not (Test-Path -LiteralPath $folder)) {
        continue
    }
    $files = @(Get-ChildItem -LiteralPath $folder -Recurse -File |
            Where-Object { $_.Extension -in '.h', '.hpp', '.inl', '.cpp' } | ForEach-Object { $_.FullName })
    if ($files.Count -eq 0) {
        continue
    }
    foreach ($m in Select-String -LiteralPath $files -Pattern $pattern -CaseSensitive) {
        $relative = [System.IO.Path]::GetRelativePath($Root, $m.Path).Replace('\', '/')
        if ($relative -match '^Runtime/Physics/[^/]+\.cpp$') {
            $allowedCount++
            continue
        }
        $errors.Add("Jolt include: ${relative}:$($m.LineNumber): $($m.Line.Trim())")
    }
}

if ($allowedCount -eq 0) {
    $errors.Add('no Jolt include under Runtime/Physics/*.cpp: the check found nothing to allow')
}

if ($errors.Count -gt 0) {
    foreach ($e in $errors) { Write-Output "[ERROR] $e" }
    exit 1
}
Write-Output "[OK] jolt include: only Runtime/Physics/*.cpp include the Jolt headers ($allowedCount lines)"
