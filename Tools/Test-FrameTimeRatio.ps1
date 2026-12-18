# Judges the GPU frame time ratio of two variants (FR-RG-07, 40_verification 3.5).
# ASCII only: Windows PowerShell 5.1 reads a UTF-8 file without BOM as the ANSI code page.
#
#   pwsh -NoProfile -File Tools\Test-FrameTimeRatio.ps1 -JsonPath Build\perf\barrier.json [-RuntimeExitCode 0]
#   pwsh -NoProfile -File Tools\Test-FrameTimeRatio.ps1 -JsonPath Build\perf\ser.json -Label "L2 ser-frame-time" [-RuntimeExitCode 0]
#     (SER trace: Release Runtime.exe --scene test_sponza --resolution 1920x1080 --frames 720
#      --compare-variants surface-cache-trace=ray-query,ser --pass-timings Build\perf\ser.json, at the end of the group)
#   pwsh -NoProfile -File Tools\Test-FrameTimeRatio.ps1 -JsonPath Build\perf\async.json -Label "L2 async-frame-time" -RequireOverlap
#     (Async compute: Release Runtime.exe --scene test_cornell_box_gi --volume-profile Tests/Scenes/gtao_and_scgi.volumeprofile
#      --resolution 1920x1080 --frames 720 --compare-variants async-compute=off,on --pass-timings Build\perf\async.json,
#      at the end of the group)
#
# Reads the JSON written by Runtime.exe --compare-variants together with --pass-timings. Compares frame_time_ratio
# (the frame_ms of the second value divided by the first) with the row of Tests\tolerances.json named by -Tolerance
# (default variant_frame_time_ratio, provisional 1.05). The adapter name must contain "RTX Spark N1X" (the reference
# GPU); otherwise the values are printed and the result is SKIP (not counted as PASS).
#   stdout: one [PASS] / [FAIL] / [SKIP] line
#   stderr: per variant frame_ms, barrier mode and count, the ratio and the limit
# With --variant-repeat, frame_time_ratio is the ratio of the medians of the repeated runs, and each variant has
# median_frame_ms and median_queue_overlap_us (printed to stderr when present).
# -RequireOverlap: the graphics and compute passes must run at the same time. When the second variant has
# median_queue_overlap_us, that value must be > 0. A JSON without it (written before --variant-repeat) is judged as
# before: queueOverlapUs > 0 in some variant. When a variant could not calibrate the queue clocks (clockCalibration
# "unavailable"), the result is SKIP.
# Exit code: 1 only for FAIL.
param(
    [Parameter(Mandatory = $true)][string]$JsonPath,
    [string]$Tolerance = 'variant_frame_time_ratio',
    [string]$TolerancesPath = '',
    [int]$RuntimeExitCode = 0,
    [string]$Label = 'L2 barrier-frame-time',
    [switch]$RequireOverlap
)

$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
$referenceGpu = 'RTX Spark N1X'
try {
    if ($RuntimeExitCode -eq 5) {
        Write-Output "[SKIP] $Label - missing data or unsupported feature (exit code 5, run Tools\GetSponza.ps1)"
        exit 0
    }
    if (-not (Test-Path -LiteralPath $JsonPath)) {
        Write-Output "[FAIL] $Label - Runtime.exe wrote no result (exit code $RuntimeExitCode), see the log"
        exit 1
    }
    if ($TolerancesPath -eq '') {
        $TolerancesPath = Join-Path (Split-Path -Parent $PSScriptRoot) 'Tests\tolerances.json'
    }
    $tolerances = Get-Content -LiteralPath $TolerancesPath -Raw -Encoding UTF8 | ConvertFrom-Json
    $row = $tolerances.PSObject.Properties[$Tolerance]
    if ($null -eq $row) {
        Write-Output "[FAIL] $Label - tolerance row $Tolerance is not in $TolerancesPath"
        exit 1
    }
    $limit = [double]$row.Value.value

    $json = Get-Content -LiteralPath $JsonPath -Raw -Encoding UTF8 | ConvertFrom-Json
    $variants = @($json.variants)
    if ($variants.Count -ne 2) {
        Write-Output "[FAIL] $Label - the result has $($variants.Count) variants, not 2"
        exit 1
    }
    $ratio = [double]$json.frame_time_ratio
    $detail = ($variants | ForEach-Object {
            $text = '{0}: frame {1:F4} ms, barrierMode {2}, barrierCount {3}, overlap {4} us, clock {5}' -f $_.value, $_.frame_ms, $_.barrierMode, $_.barrierCount, $_.queueOverlapUs, $_.clockCalibration
            if ($null -ne $_.PSObject.Properties['median_frame_ms']) {
                $text += ', median of {0} runs: frame {1:F4} ms, overlap {2} us' -f @($_.runs).Count, $_.median_frame_ms, $_.median_queue_overlap_us
            }
            $text
        }) -join '; '
    $numbers = '{0}; ratio {1:F4} (limit {2}); {3}x{4}; adapter: {5}' -f $detail, $ratio, $limit, $json.width, $json.height, $json.adapter
    [Console]::Error.WriteLine("frame time ratio: $numbers")

    $dlm = 0
    if ($null -ne $json.debug_layer_messages) { $dlm = [int]$json.debug_layer_messages }
    if ($dlm -ne 0) {
        Write-Output "[FAIL] $Label - Debug Layer messages: $dlm $numbers"
        exit 1
    }
    if ($RuntimeExitCode -ne 0) {
        Write-Output "[FAIL] $Label - Runtime.exe exit code $RuntimeExitCode $numbers"
        exit 1
    }
    if ($RequireOverlap) {
        if (@($variants | Where-Object { [string]$_.clockCalibration -ne 'ok' }).Count -gt 0) {
            Write-Output "[SKIP] $Label - the queue clocks cannot be calibrated (not counted as PASS). $numbers"
            exit 0
        }
        $medianOverlap = $variants[1].PSObject.Properties['median_queue_overlap_us']
        if ($null -ne $medianOverlap) {
            $overlap = [double]$medianOverlap.Value
        } else {
            $overlap = ($variants | ForEach-Object { [double]$_.queueOverlapUs } | Measure-Object -Maximum).Maximum
        }
        if ($overlap -le 0) {
            Write-Output "[FAIL] $Label - the graphics and compute queues never ran at the same time $numbers"
            exit 1
        }
    }
    if ([string]$json.adapter -notlike "*$referenceGpu*") {
        Write-Output "[SKIP] $Label - not the reference GPU ($referenceGpu), values recorded (not counted as PASS). $numbers"
        exit 0
    }
    if ($ratio -le 0) {
        Write-Output "[FAIL] $Label - the frame time ratio is not measured $numbers"
        exit 1
    }
    if ($ratio -le $limit) {
        Write-Output "[PASS] $Label - $numbers"
        exit 0
    }
    Write-Output "[FAIL] $Label - the ratio is over the limit $numbers"
    exit 1
} catch {
    Write-Output "[FAIL] $Label - $($_.Exception.Message)"
    exit 1
}
