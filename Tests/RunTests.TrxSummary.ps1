param([string]$TrxPath, [int]$TestExitCode)

$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
try {
    [xml]$trx = Get-Content -LiteralPath $TrxPath -Raw -Encoding UTF8
    $results = @($trx.TestRun.Results.UnitTestResult)
    if (-not $trx.TestRun.ResultSummary.Counters) { throw 'TRX counters missing' }
    $passed = @($results | Where-Object outcome -eq 'Passed').Count
    $failed = @($results | Where-Object outcome -eq 'Failed').Count
    $skipped = @($results | Where-Object outcome -eq 'NotExecuted').Count
    $status = if ($TestExitCode -eq 0 -and $failed -eq 0) { 'PASS' } else { 'FAIL' }
    Write-Output "[$status] L1 C# unit tests (xUnit) - passed $passed, failed $failed, skipped $skipped"
    foreach ($result in $results | Where-Object outcome -eq 'NotExecuted') {
        $reason = ([string]$result.Output.ErrorInfo.Message) -replace '[\r\n]+', ' '
        Write-Output "[SKIP] $($result.testName) - $reason"
    }
    if ($status -eq 'FAIL') { exit 1 }
} catch {
    Write-Output '[FAIL] L1 C# unit tests (xUnit) - TRX summary failed'
    [Console]::Error.WriteLine($_)
    exit 1
}
