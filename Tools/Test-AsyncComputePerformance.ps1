# Judge the GPU frame time of async compute on against off.
# ASCII only: Windows PowerShell 5.1 reads a UTF-8 file without BOM as the ANSI code page.
#
#   pwsh -NoProfile -File Tools\Test-AsyncComputePerformance.ps1                        Release
#   pwsh -NoProfile -File Tools\Test-AsyncComputePerformance.ps1 -WorkTree <worktree> [-Configuration Debug]
#
# Runtime.exe must be built first (Tools\sd.ps1 build -Project Runtime). This script does not build.
# Runtime.exe draws test_cornell_box_gi with GTAO and SCGI at 1080p, async compute off and on in turn, 5 times each,
# and writes Build\perf\async_performance.json. Tools\Test-FrameTimeRatio.ps1 then judges:
#   the ratio of the medians (on / off) <= async_compute_frame_time_ratio of Tests\tolerances.json, and
#   the median overlap of the graphics and compute queues of on > 0 us.
# Only a Release run on the reference GPU is a judgement: another GPU gives SKIP, and a Debug run only checks
# that the steps connect (its values are not a result).
#   stdout: one [PASS] / [FAIL] / [SKIP] line
# The Runtime.exe output goes to Build\perf\async_performance.log.
# Exit code: 0 = PASS or SKIP, 1 = FAIL, 2 = could not start (Runtime.exe not found).
param(
    [string]$WorkTree = (Split-Path -Parent $PSScriptRoot),
    [ValidateSet('Release', 'Debug')][string]$Configuration = 'Release'
)

$ErrorActionPreference = 'Stop'
$WorkTree = (Resolve-Path -LiteralPath $WorkTree).Path
$buildDir = Join-Path $WorkTree 'Build'
$exe = Join-Path $buildDir "bin\$Configuration\Runtime.exe"
if (-not (Test-Path -LiteralPath $exe)) { Write-Host "Runtime.exe not found: $exe (build it first)"; exit 2 }

$perfDir = Join-Path $buildDir 'perf'
$json = Join-Path $perfDir 'async_performance.json'
$log = Join-Path $perfDir 'async_performance.log'
New-Item -ItemType Directory -Force -Path $perfDir | Out-Null
# A JSON left by an earlier run must not be judged when this run writes none.
if (Test-Path -LiteralPath $json) { Remove-Item -LiteralPath $json -Force }

# The scene and the volume profile are resolved from the current directory.
Push-Location -LiteralPath $WorkTree
try {
    & $exe --scene test_cornell_box_gi --volume-profile Tests/Scenes/gtao_and_scgi.volumeprofile --resolution 1920x1080 `
        --frames 720 --compare-variants async-compute=off,on --variant-repeat 5 --pass-timings $json *> $log
    $rc = $LASTEXITCODE
}
finally { Pop-Location }

$lines = @(& pwsh -NoProfile -File (Join-Path $PSScriptRoot 'Test-FrameTimeRatio.ps1') -JsonPath $json `
        -TolerancesPath (Join-Path $WorkTree 'Tests\tolerances.json') -Tolerance async_compute_frame_time_ratio `
        -RequireOverlap -Label 'Async compute performance' -RuntimeExitCode $rc 2>> $log | ForEach-Object { "$_" })
$judgeCode = $LASTEXITCODE
$lines | ForEach-Object { Write-Output $_ }
if ($judgeCode -ne 0 -or ($lines -match '^\[FAIL\]')) { exit 1 }
exit 0
