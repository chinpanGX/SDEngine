# Judges the average GPU frame time of test_sponza against 16.6 ms (60 fps) for one group of features.
# ASCII only: Windows PowerShell 5.1 reads a UTF-8 file without BOM as the ANSI code page.
#
#   pwsh -NoProfile -File Tools\Test-FrameTime.ps1 [-WorkTree <worktree>] [-Config Tests\Perf\<nn>_<group>.json]
#        [-Configuration Release|Debug] [-ForceNonReference]
#
# Run by hand at the end of a group, outside RunTests.bat. Does not build (build Runtime first, Release).
# Runs Runtime.exe with the arguments of the config file plus --frames 720 --pass-timings <json>, without the Debug
# Layer and GPU-Based Validation. Runtime.exe discards the first 120 frames and averages every frame after them (600).
#
# Config file (Tests\Perf\<nn>_<group>.json): {"description": "...", "arguments": ["--scene", "test_sponza", ...]}.
# The arguments turn on every feature that exists when the group is finished. Paths in them are relative to the
# worktree. Without -Config, the file with the largest leading number is used (the group in progress). Files of
# earlier groups stay.
#
#   stdout: one [PASS] / [FAIL] / [SKIP] line with the discarded frames, the averaged frames and the average
#   stderr: per pass average_ms (to record)
#   result JSON: Build\perf\<config name>.json
# SKIP (not counted as PASS): the adapter name does not contain "RTX Spark N1X" (the values are still printed),
# the configuration is not Release (the values are for reference), or Runtime.exe exits with 5 (no Sponza, run
# Tools\GetSponza.ps1). -ForceNonReference treats the adapter as not the reference GPU, to check the SKIP path.
# Exit code: 1 for FAIL, 2 when it cannot start (no Runtime.exe, no config file, bad config), otherwise 0.
param(
    [string]$WorkTree = '',
    [string]$Config = '',
    [ValidateSet('Release', 'Debug')][string]$Configuration = 'Release',
    [switch]$ForceNonReference
)

$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
$referenceGpu = 'RTX Spark N1X'
$limitMs = 16.6
$frames = 720
$label = 'frame-time'
# The script owns these, so that every config is measured the same way.
$reserved = @('--frames', '--pass-timings', '--debug-layer', '--gpu-validation', '--compare-variants')

if ($WorkTree -eq '') { $WorkTree = Split-Path -Parent $PSScriptRoot }
$WorkTree = (Resolve-Path -LiteralPath $WorkTree).Path
if ($Config -eq '') {
    $latest = Get-ChildItem -LiteralPath (Join-Path $WorkTree 'Tests\Perf') -Filter '*.json' -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match '^\d+_' } | Sort-Object { [int]($_.Name -replace '_.*$', '') } | Select-Object -Last 1
    if ($null -eq $latest) {
        Write-Output "[FAIL] $label - no config file in Tests\Perf"
        exit 2
    }
    $Config = $latest.FullName
} elseif (-not [System.IO.Path]::IsPathRooted($Config)) {
    $Config = Join-Path $WorkTree $Config
}
if (-not (Test-Path -LiteralPath $Config)) {
    Write-Output "[FAIL] $label - config file not found: $Config"
    exit 2
}
$name = [System.IO.Path]::GetFileNameWithoutExtension($Config)
$label = "frame-time $name"
$exe = Join-Path $WorkTree "Build\bin\$Configuration\Runtime.exe"
if (-not (Test-Path -LiteralPath $exe)) {
    Write-Output "[FAIL] $label - $exe not found, build Runtime ($Configuration) first"
    exit 2
}

try {
    $arguments = @((Get-Content -LiteralPath $Config -Raw -Encoding UTF8 | ConvertFrom-Json).arguments)
    $bad = @($arguments | Where-Object { $reserved -contains $_ })
    if ($arguments.Count -eq 0 -or $bad.Count -gt 0) {
        Write-Output "[FAIL] $label - the config needs arguments, without $($reserved -join ', ') (found: $($bad -join ', '))"
        exit 2
    }
    $outDir = Join-Path $WorkTree 'Build\perf'
    New-Item -ItemType Directory -Force -Path $outDir | Out-Null
    $jsonPath = Join-Path $outDir "$name.json"
    Remove-Item -LiteralPath $jsonPath -ErrorAction SilentlyContinue

    Push-Location -LiteralPath $WorkTree
    try {
        & $exe @arguments --frames $frames --pass-timings $jsonPath *> (Join-Path $outDir "$name.log")
        $exitCode = $LASTEXITCODE
    } finally {
        Pop-Location
    }
    if ($exitCode -eq 5) {
        Write-Output "[SKIP] $label - missing data or unsupported feature (exit code 5, run Tools\GetSponza.ps1)"
        exit 0
    }
    if (-not (Test-Path -LiteralPath $jsonPath)) {
        Write-Output "[FAIL] $label - Runtime.exe wrote no result (exit code $exitCode), see Build\perf\$name.log"
        exit 1
    }
    $json = Get-Content -LiteralPath $jsonPath -Raw -Encoding UTF8 | ConvertFrom-Json
    $frameMs = [double]$json.frame_ms
    $averaged = [int]$json.sample_count
    $expected = $frames - [int]$json.discarded_frames
    foreach ($pass in @($json.passes)) {
        if (-not $pass.culled) { [Console]::Error.WriteLine(('  {0,-40} {1:F4} ms' -f $pass.name, $pass.average_ms)) }
    }
    $numbers = 'discarded {0} frames, averaged {1} frames, average {2:F4} ms (limit {3} ms); {4}x{5}; {6}; adapter: {7}' -f `
        $json.discarded_frames, $averaged, $frameMs, $limitMs, $json.width, $json.height, $Configuration, $json.adapter

    # The pass time check of Runtime.exe (exit code 1) is not this limit, so only a crash or a bad run fails here.
    if ($exitCode -ne 0 -and $exitCode -ne 1) {
        Write-Output "[FAIL] $label - Runtime.exe exit code $exitCode $numbers"
        exit 1
    }
    if ($averaged -ne $expected -or $frameMs -le 0) {
        Write-Output "[FAIL] $label - the frame time is not measured over $expected frames. $numbers"
        exit 1
    }
    if ($ForceNonReference -or [string]$json.adapter -notlike "*$referenceGpu*") {
        Write-Output "[SKIP] $label - not the reference GPU ($referenceGpu), values recorded (not counted as PASS). $numbers"
        exit 0
    }
    if ($Configuration -ne 'Release') {
        Write-Output "[SKIP] $label - only Release is judged, values for reference (not counted as PASS). $numbers"
        exit 0
    }
    if ($frameMs -le $limitMs) {
        Write-Output "[PASS] $label - $numbers"
        exit 0
    }
    Write-Output "[FAIL] $label - the average is over the limit. $numbers"
    exit 1
} catch {
    Write-Output "[FAIL] $label - $($_.Exception.Message)"
    exit 1
}
