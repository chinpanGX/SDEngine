# Start Tests\RunTests.bat in a worktree and wait for it in short steps (D-PH-42). ASCII only.
#
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Run-Tests.ps1 -WorkTree <worktree> [-Configuration Debug|Release] [-Filter <UI filter|none>] [-NoImages]
#
# Why: a subagent's shell command is moved to the background after about 180 s even with a longer timeout,
# and the agent then waited with fixed sleeps. This script starts RunTests.bat once, waits at most
# -WaitSeconds (default 170, below the 180 s limit), and returns as soon as the run ends.
#
# Output and exit code:
#   RUNNING ...  exit 3   the run goes on. Run the SAME command again to keep waiting (it does not start a second run).
#   DONE ...     exit 0   RESULT: PASS. Prints Build\test-results.txt.
#   DONE ...     exit 1   RESULT is not PASS. Prints Build\test-results.txt. Read Build\test-log.txt only with rg.
#
# The run state is kept in <worktree>\Build\run-tests.state.json until a DONE is printed.
# RunTests.bat is always called through cmd from here, so the Git Bash quoting problem does not happen.
param(
    [string]$WorkTree = (Split-Path -Parent $PSScriptRoot),

    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Debug',

    # 2nd argument of RunTests.bat: dotnet test --filter for the L2 UI automation, or 'none'. Empty = run all.
    [string]$Filter = '',

    # 3rd argument of RunTests.bat 'noimages': skip the L2 image tests (the Release run at the end of a group, D-PH-51).
    [switch]$NoImages,

    [ValidateRange(1, 175)]
    [int]$WaitSeconds = 170
)

$ErrorActionPreference = 'Stop'
# git and the test results print UTF-8 (Japanese commit subjects).
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$OutputEncoding = [System.Text.Encoding]::UTF8
$WorkTree = (Resolve-Path -LiteralPath $WorkTree).Path
$bat = Join-Path $WorkTree 'Tests\RunTests.bat'
if (-not (Test-Path -LiteralPath $bat)) { throw "Not found: $bat" }
$buildDir = Join-Path $WorkTree 'Build'
if (-not (Test-Path -LiteralPath $buildDir)) { New-Item -ItemType Directory -Path $buildDir | Out-Null }
$stateFile = Join-Path $buildDir 'run-tests.state.json'
$results = Join-Path $buildDir 'test-results.txt'

function Get-LiveProcess($state) {
    $p = Get-Process -Id $state.Pid -ErrorAction SilentlyContinue
    if (-not $p) { return $null }
    # A new process can reuse the id. Compare the start time too (as ticks: ConvertFrom-Json turns date strings into DateTime).
    try { if ($p.StartTime.ToUniversalTime().Ticks -ne [long]$state.ProcessStartTicks) { return $null } } catch { return $null }
    return $p
}

$state = $null
if (Test-Path -LiteralPath $stateFile) {
    $state = Get-Content -LiteralPath $stateFile -Raw | ConvertFrom-Json
    if ($state.Configuration -ne $Configuration -or $state.Filter -ne $Filter -or [bool]$state.NoImages -ne [bool]$NoImages) {
        Write-Output "NOTE: waiting for the run already started with Configuration=$($state.Configuration) Filter='$($state.Filter)' (not the arguments given now)."
    }
}

if (-not $state) {
    $filterArg = ''
    if ($Filter) { $filterArg = " `"$Filter`"" }
    if ($NoImages) {
        $uiArg = $Filter
        if (-not $uiArg) { $uiArg = '' }
        $filterArg = " `"$uiArg`" noimages"
    }
    # /s: strip only the outer quotes, so the quoted path and filter stay intact.
    $cmdLine = "/d /s /c `"`"$bat`" $Configuration$filterArg > NUL 2>&1`""
    $p = Start-Process -FilePath 'cmd.exe' -ArgumentList $cmdLine -WorkingDirectory $WorkTree -WindowStyle Hidden -PassThru
    $state = [pscustomobject]@{
        Pid           = $p.Id
        ProcessStartTicks = $p.StartTime.ToUniversalTime().Ticks
        StartedTicks  = (Get-Date).ToUniversalTime().Ticks
        Configuration = $Configuration
        Filter        = $Filter
        NoImages      = [bool]$NoImages
    }
    $state | ConvertTo-Json | Set-Content -LiteralPath $stateFile -Encoding ascii
    Write-Output "STARTED RunTests.bat $Configuration$filterArg in $WorkTree"
}

$live = Get-LiveProcess $state
if ($live) {
    Wait-Process -Id $live.Id -Timeout $WaitSeconds -ErrorAction SilentlyContinue
    $live = Get-LiveProcess $state
}

$elapsed = [int](((Get-Date).ToUniversalTime().Ticks - [long]$state.StartedTicks) / 1e7)
if ($live) {
    Write-Output "RUNNING (elapsed $elapsed s). Run the same command again to keep waiting. Do not sleep."
    exit 3
}

Remove-Item -LiteralPath $stateFile -Force
Write-Output "DONE in $elapsed s"
if (-not (Test-Path -LiteralPath $results)) {
    Write-Output "Build\test-results.txt was not written. See Build\test-log.txt."
    exit 1
}
$text = Get-Content -LiteralPath $results
$text
if ($text -match '^RESULT: PASS') { exit 0 }
exit 1
