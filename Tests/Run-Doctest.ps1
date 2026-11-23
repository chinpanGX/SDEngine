# Run Runtime.Tests.exe (doctest) split into ranges in parallel processes, and print the outputs in order (D-PH-42).
# ASCII only: Windows PowerShell 5.1 reads a UTF-8 file without BOM as the ANSI code page.
#
#   pwsh -NoProfile -File Tests\Run-Doctest.ps1 -Exe <Runtime.Tests.exe> [-Shards <n>] [-- <doctest filters>]
#
# Why: the C++ unit tests take about 50 s one by one, about half of RunTests.bat. doctest has no parallel run,
# so the tests passing the filters are numbered (--count) and each process runs one range (--first / --last).
# Tests must not share fixed files or ports (use MakeTemporaryDirectory / TemporaryDirectory and port 0).
#
# Exit: 0 when every range passed, otherwise the first non-zero exit code.
param(
    [Parameter(Mandatory = $true)]
    [string]$Exe,

    # 0 = choose from the number of logical processors (at most 4).
    [int]$Shards = 0,

    # doctest filters given to every range, e.g. --test-suite-exclude=RequiresSponza
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$DoctestArgs = @()
)

$ErrorActionPreference = 'Stop'
$Exe = (Resolve-Path -LiteralPath $Exe).Path

# Number of tests passing the filters: "[doctest] unskipped test cases passing the current filters: N"
$countText = & $Exe --count @DoctestArgs 2>&1 | Out-String
if ($countText -notmatch 'passing the current filters:\s*(\d+)') {
    Write-Output $countText
    Write-Output 'Run-Doctest: could not read the number of test cases (--count).'
    exit 1
}
$total = [int]$Matches[1]

if ($Shards -le 0) { $Shards = [Math]::Min(4, [Math]::Max(1, [int]([Environment]::ProcessorCount / 4))) }
if ($Shards -gt $total) { $Shards = [Math]::Max(1, $total) }

if ($Shards -le 1) {
    & $Exe @DoctestArgs
    exit $LASTEXITCODE
}

$tempDir = Join-Path ([IO.Path]::GetTempPath()) ("sdengine-doctest-{0}" -f $PID)
New-Item -ItemType Directory -Force -Path $tempDir | Out-Null
$procs = @()
try {
    $size = [Math]::Ceiling($total / $Shards)
    for ($i = 0; $i -lt $Shards; $i++) {
        $first = $i * $size + 1
        $last = [Math]::Min($total, ($i + 1) * $size)
        if ($first -gt $last) { break }
        $out = Join-Path $tempDir "shard$i.out.txt"
        $err = Join-Path $tempDir "shard$i.err.txt"
        $argList = @("--first=$first", "--last=$last") + $DoctestArgs
        $p = Start-Process -FilePath $Exe -ArgumentList $argList -WorkingDirectory (Get-Location).Path `
            -RedirectStandardOutput $out -RedirectStandardError $err -NoNewWindow -PassThru
        $procs += [pscustomobject]@{ Process = $p; Out = $out; Err = $err; First = $first; Last = $last }
    }

    $code = 0
    foreach ($s in $procs) {
        $s.Process.WaitForExit()
        $exit = $s.Process.ExitCode
        Write-Output ("===== doctest range {0}-{1} of {2} (exit {3}) =====" -f $s.First, $s.Last, $total, $exit)
        if (Test-Path -LiteralPath $s.Out) { Get-Content -LiteralPath $s.Out }
        if (Test-Path -LiteralPath $s.Err) { Get-Content -LiteralPath $s.Err }
        if ($exit -ne 0 -and $code -eq 0) { $code = $exit }
    }
    Write-Output ("Run-Doctest: {0} test cases in {1} parallel ranges, exit {2}" -f $total, $procs.Count, $code)
    exit $code
} finally {
    Remove-Item -LiteralPath $tempDir -Recurse -Force -ErrorAction SilentlyContinue
}
