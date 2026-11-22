param(
    [string]$TrxPath,
    [int]$TestExitCode,
    [string]$Label = 'L1 C# unit tests (xUnit)',
    [switch]$AllowAllSkipped
)

$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
try {
    [xml]$trx = Get-Content -LiteralPath $TrxPath -Raw -Encoding UTF8
    $results = @($trx.TestRun.Results.UnitTestResult)
    if (-not $trx.TestRun.ResultSummary.Counters) { throw 'TRX counters missing' }
    $passed = @($results | Where-Object outcome -eq 'Passed').Count
    $failed = @($results | Where-Object outcome -eq 'Failed').Count
    $skipped = @($results | Where-Object outcome -eq 'NotExecuted').Count
    $status = if ($TestExitCode -ne 0 -or $failed -ne 0) {
        'FAIL'
    } elseif ($AllowAllSkipped -and $skipped -gt 0 -and $skipped -eq $results.Count) {
        'SKIP'
    } else {
        'PASS'
    }
    Write-Output "[$status] $Label - passed $passed, failed $failed, skipped $skipped"
    foreach ($result in $results | Where-Object outcome -eq 'NotExecuted') {
        $reason = ([string]$result.Output.ErrorInfo.Message) -replace '[\r\n]+', ' '
        Write-Output "[SKIP] $($result.testName) - $reason"
    }
    if ($status -eq 'FAIL') { exit 1 }
} catch {
    Write-Output "[FAIL] $Label - TRX summary failed"
    [Console]::Error.WriteLine($_)
    exit 1
}
