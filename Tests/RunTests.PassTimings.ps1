# Reads the JSON written by Runtime.exe --pass-timings (FR-DBG-03) and prints one result line.
# ASCII only: Windows PowerShell 5.1 reads a UTF-8 file without BOM as the ANSI code page.
#   stdout: the [PASS] / [FAIL] / [SKIP] line for Build\test-results.txt
#   stderr: per-pass averages, total, frame time, ratio and adapter name (goes to Build\test-log.txt)
# Exit code: 1 only for FAIL.
param(
    [string]$JsonPath,
    [int]$RuntimeExitCode
)

$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
$label = 'L2 pass GPU timings'
try {
    if ($RuntimeExitCode -eq 5) {
        Write-Output "[SKIP] $label - missing data (exit code 5, run Tools\GetSponza.ps1)"
        exit 0
    }
    if (-not (Test-Path -LiteralPath $JsonPath)) {
        Write-Output "[FAIL] $label - Runtime.exe wrote no result (exit code $RuntimeExitCode), see the log"
        exit 1
    }
    $json = Get-Content -LiteralPath $JsonPath -Raw -Encoding UTF8 | ConvertFrom-Json
    $detail = ($json.passes | ForEach-Object {
            $state = if ($_.culled) { 'culled' } else { ('{0:F4} ms' -f $_.average_ms) }
            "$($_.name)=$state"
        }) -join ', '
    $numbers = 'passes: {0}; total {1:F4} ms; frame {2:F4} ms; ratio {3:F3}; samples {4}; {5}x{6}; adapter: {7}' -f `
        $detail, $json.total_ms, $json.frame_ms, $json.ratio, $json.sample_count, $json.width, $json.height, $json.adapter
    [Console]::Error.WriteLine("pass timings: $numbers")
    [Console]::Error.WriteLine("pass timings: result=$($json.result) reason=$($json.reason)")
    $dlm = 0
    if ($null -ne $json.debug_layer_messages) { $dlm = [int]$json.debug_layer_messages }
    if ($json.result -eq 'pass' -or $json.result -eq 'skip') {
        if ($dlm -ne 0) {
            Write-Output "[FAIL] $label - Debug Layer messages: $dlm $numbers"
            exit 1
        }
        if ($RuntimeExitCode -ne 0) {
            Write-Output "[FAIL] $label - Runtime.exe exit code $RuntimeExitCode $numbers"
            exit 1
        }
    }
    switch ($json.result) {
        'pass' { Write-Output "[PASS] $label - $numbers"; exit 0 }
        'skip' { Write-Output "[SKIP] $label - not the reference GPU, values recorded (not counted as PASS). $numbers"; exit 0 }
        default { Write-Output "[FAIL] $label - $($json.reason) $numbers"; exit 1 }
    }
} catch {
    Write-Output "[FAIL] $label - $($_.Exception.Message)"
    exit 1
}
