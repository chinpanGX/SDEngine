# Functions that run the script tests of the project and turn the result into report lines. ASCII only.
# Loading this file runs nothing: Run-ScheduledTests.ps1 and Tests/Check-ScheduledTests.ps1 dot-source it.
# Both functions return Lines (to print) and Fails (the FAIL lines without "[FAIL] ", used as task names,
# so they must not contain counts or times).

function Get-ScriptTestReport {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][ValidateSet('edit', 'play')][string]$Mode,
        [Parameter(Mandatory)][int]$ExitCode,
        [Parameter(Mandatory)][AllowEmptyString()][string]$Json
    )
    $fails = @()
    $summary = 'FAIL'
    if ($ExitCode -ne 0) { $fails = @("script-tests: $Mode exit $ExitCode") }
    else {
        $result = try { ConvertFrom-Json -InputObject $Json -ErrorAction Stop } catch { $null }
        if ($result.ok -is [bool] -and $result.build.ok -eq $false) { $fails = @("script-tests: $Mode build") }
        else {
            $tests = @($result.tests | Where-Object { $null -ne $_ })
            $failed = @($tests | Where-Object { -not $_.passed })
            # A result that is not ok but names no failed test must not look like a pass.
            if ($result.ok -isnot [bool] -or (-not $result.ok -and $failed.Count -eq 0)) { $fails = @("script-tests: $Mode no result JSON") }
            else {
                $fails = @($failed | ForEach-Object { "script-tests: $Mode $($_.assembly).$($_.name)" })
                $summary = "PASS $($tests.Count - $failed.Count), FAIL $($failed.Count)"
            }
        }
    }
    [pscustomobject]@{
        Lines = @($fails | ForEach-Object { "[FAIL] $_" }) + "RESULT: script-tests $Mode $summary"
        Fails = $fails
    }
}

function Invoke-ScriptTest {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][string]$Cli,
        [Parameter(Mandatory)][string]$WorkTree,
        [Parameter(Mandatory)][ValidateSet('edit', 'play')][string]$Mode
    )
    if (-not (Test-Path -LiteralPath $Cli)) {
        return [pscustomobject]@{ Lines = @("skipped: $Cli not found (the Debug build failed)"); Fails = @() }
    }
    $out = @(& $Cli test $Mode --project $WorkTree 2>&1)
    $code = $LASTEXITCODE
    # Warnings go to the standard error and would break the JSON.
    $json = @($out | Where-Object { $_ -isnot [System.Management.Automation.ErrorRecord] }) -join "`n"
    $report = Get-ScriptTestReport -Mode $Mode -ExitCode $code -Json $json
    if ($code -ne 0) {
        $errorLines = @($out | Where-Object { $_ -is [System.Management.Automation.ErrorRecord] } | Select-Object -First 10 | ForEach-Object { $_.Exception.Message })
        $report.Lines = $errorLines + $report.Lines
    }
    $report
}
