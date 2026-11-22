# Run clang-format (the one that ships with Visual Studio, following .clang-format) on the C++ files git sees as changed.
# ASCII only: Windows PowerShell 5.1 reads a UTF-8 file without BOM as the ANSI code page.
#
#   pwsh -NoProfile -File Tools\Format-Changed.ps1           rewrite the changed .h / .cpp files
#   pwsh -NoProfile -File Tools\Format-Changed.ps1 -Check    do not rewrite; list the files that need formatting, exit 1 if any
#
# Changed = modified, added, or untracked (against HEAD). Files under External/ and Build/ are skipped.
param(
    [switch]$Check
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw 'Visual Studio was not found (vswhere.exe is missing).' }
$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.ARM64 -property installationPath | Select-Object -First 1
if (-not $vsPath) { throw 'Visual Studio with the C++ ARM64 tools was not found.' }
$clangFormat = Join-Path $vsPath 'VC\Tools\Llvm\ARM64\bin\clang-format.exe'
if (-not (Test-Path $clangFormat)) { throw "clang-format.exe was not found: $clangFormat" }

Push-Location $root
try {
    $lines = @(& git status --porcelain=v1 --untracked-files=all)
    if ($LASTEXITCODE -ne 0) { throw 'git status failed.' }
    $files = @()
    foreach ($l in $lines) {
        if ($l.Length -lt 4) { continue }
        if ($l.Substring(0, 2) -match 'D') { continue }          # deleted
        $p = $l.Substring(3)
        if ($p -match ' -> ') { $p = ($p -split ' -> ')[-1] }    # rename: take the new name
        $p = $p.Trim('"')
        if ($p -notmatch '\.(h|cpp)$') { continue }
        if ($p -match '^(External|Build|packages)/') { continue }
        if (Test-Path -LiteralPath $p) { $files += $p }
    }

    if ($files.Count -eq 0) { Write-Host 'No changed C++ files.'; exit 0 }

    if ($Check) {
        $bad = @()
        foreach ($f in $files) {
            # --dry-run -Werror: exit code is non-zero when the file would change.
            & $clangFormat --dry-run -Werror --style=file $f 2>&1 | Out-Null
            if ($LASTEXITCODE -ne 0) { $bad += $f }
        }
        if ($bad.Count -gt 0) {
            $bad | ForEach-Object { Write-Host "NEEDS FORMAT: $_" }
            Write-Host "$($bad.Count) of $($files.Count) files need formatting."
            exit 1
        }
        Write-Host "Format OK ($($files.Count) files)."
        exit 0
    }

    foreach ($f in $files) {
        & $clangFormat -i --style=file $f
        if ($LASTEXITCODE -ne 0) { throw "clang-format failed: $f" }
    }
    Write-Host "Formatted $($files.Count) files."
}
finally { Pop-Location }
