# Judges the per-frame heap allocations of each test scene. The scheduled test (Run-ScheduledTests.ps1)
# runs it, outside RunTests.bat.
# ASCII only: Windows PowerShell 5.1 reads a UTF-8 file without BOM as the ANSI code page.
#
#   pwsh -NoProfile -File Tools\Test-HeapAllocations.ps1 [-Configuration Release|Debug] [-Scenes a,b] [-WorkTree <dir>]
#
# Runs Build\bin\<Configuration>\Runtime.exe --scene <name> --count-allocations for each test scene. Runtime.exe
# discards the first 60 frames, counts the allocations of frames 61..660 and prints "allocation_count=N".
# The scenes default to the test scene list (FR-TST-04): the names registered in TEST_SCENES of
# Runtime\Runtime\TestScenes.cpp.
#   Release: one [PASS] / [FAIL] / [SKIP] line per scene on stdout. FAIL when the count is not 0; the call stacks
#            Runtime.exe printed go to stderr.
#   Debug:   one [INFO] line per scene with the count, for reference only (the Debug STL allocates, D-ENG-40).
# Exit code: 1 for a failed measurement in either build or a nonzero Release count.
param(
    [ValidateSet('Release', 'Debug')][string]$Configuration = 'Release',
    [string[]]$Scenes = @(),
    [string]$WorkTree = ''
)

$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
if ($WorkTree -eq '') {
    $WorkTree = Split-Path -Parent $PSScriptRoot
}
$WorkTree = (Resolve-Path -LiteralPath $WorkTree).Path
$runtime = Join-Path $WorkTree "Build\bin\$Configuration\Runtime.exe"
$failed = $false
Push-Location -LiteralPath $WorkTree
try {
    if (-not (Test-Path -LiteralPath $runtime)) {
        Write-Output "[FAIL] L2 heap-allocations - $runtime is not built"
        exit 1
    }
    if ($Scenes.Count -eq 0) {
        # The scenes registered in TEST_SCENES (FR-TST-04). The manifest may list images of unimplemented scenes.
        $source = Get-Content -LiteralPath (Join-Path $WorkTree 'Runtime\Runtime\TestScenes.cpp') -Raw -Encoding UTF8
        $Scenes = @([regex]::Matches($source, '\{"(test_[A-Za-z0-9_]+)",\s*&Render') |
            ForEach-Object { $_.Groups[1].Value })
        if ($Scenes.Count -eq 0) {
            throw 'no scenes found in TEST_SCENES of Runtime\Runtime\TestScenes.cpp'
        }
    }
    # The toon outline scenes read the derived models in Build\TestData\Toon (FR-TOON-04), made like RunTests.bat does.
    & pwsh -NoProfile -File (Join-Path $WorkTree 'Tools\Make-ToonOutlineVariants.ps1') | Out-Null
    if ($LASTEXITCODE -ne 0) {
        throw 'Make-ToonOutlineVariants.ps1 failed'
    }
    $images = (Get-Content -LiteralPath (Join-Path $WorkTree 'Tests\Images\manifest.json') -Raw -Encoding UTF8 |
        ConvertFrom-Json).images
    foreach ($scene in $Scenes) {
        $label = "L2 heap-allocations $scene ($Configuration)"
        $sceneArgs = @($images.$scene.args | Where-Object { $null -ne $_ })
        $frameIndex = [array]::IndexOf($sceneArgs, '--frames')
        if ($frameIndex -ge 0) {
            $sceneArgs[$frameIndex + 1] = '660'
        } else {
            $sceneArgs += @('--frames', '660')
        }
        $output = & $runtime --scene $scene @sceneArgs --count-allocations 2>&1 | ForEach-Object { "$_" }
        $exitCode = $LASTEXITCODE
        if ($exitCode -eq 5) {
            Write-Output "[SKIP] $label - missing data or unsupported feature (exit code 5)"
            continue
        }
        $match = $output | Select-String -Pattern 'allocation_count=(\d+)' | Select-Object -Last 1
        if ($null -eq $match) {
            $failed = $true
            Write-Output "[FAIL] $label - no count (exit code $exitCode)"
            $output | ForEach-Object { [Console]::Error.WriteLine($_) }
            continue
        }
        $count = [uint64]$match.Matches[0].Groups[1].Value
        if ($Configuration -eq 'Debug' -and $exitCode -eq 0) {
            Write-Output "[INFO] $label - allocation_count=$count (reference only, D-ENG-40)"
            continue
        }
        if ($count -eq 0 -and $exitCode -eq 0) {
            Write-Output "[PASS] $label - allocation_count=0"
            continue
        }
        $failed = $true
        Write-Output "[FAIL] $label - allocation_count=$count (exit code $exitCode)"
        $output | ForEach-Object { [Console]::Error.WriteLine($_) }
    }
} catch {
    Write-Output "[FAIL] L2 heap-allocations - $($_.Exception.Message)"
    exit 1
} finally {
    Pop-Location
}
if ($failed) {
    exit 1
}
exit 0
