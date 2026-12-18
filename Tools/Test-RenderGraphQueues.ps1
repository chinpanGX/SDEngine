# Judges that the named Render Graph passes run on the compute queue (FR-RG-08 (b), FR-GI-07).
# ASCII only: Windows PowerShell 5.1 reads a UTF-8 file without BOM as the ANSI code page.
#
#   pwsh -NoProfile -File Tools\Test-RenderGraphQueues.ps1 -JsonPath Build\perf\render_graph.json [-RuntimeExitCode 0]
#
# Reads the JSON written by Runtime.exe --dump-render-graph (passes[].name, passes[].queue, passes[].culled).
# -Required: each pass must be in the graph and its queue must be Compute. The default is GTAO and the four SCGI cache
# passes: the judged scene must draw both (Tests\RunTests.bat :l2asyncqueues).
# -IfPresent: each pass that is in the graph must have the queue Compute (for a scene that may not draw it).
# -RequireGraphicsOnly: judges the opposite instead. Every pass that is not culled must have the queue
# Graphics. -Required and -IfPresent are not used.
# -RequireDeclared / -DeclaredIfPresent: judges the declared reads and writes instead (accesses[].pass). Each
# -RequireDeclared pass must be in the graph with one access or more. Each -DeclaredIfPresent pass that is in the graph
# must have one access or more. -Required and -IfPresent are not used.
# -RequireGraphicsBetween "A:B",...: judges the order of the passes instead. Between pass A and pass B (the order of
# passes[]) there must be one pass or more that is not culled and has the queue Graphics. Without it the two queues
# cannot overlap: the reader of the compute result follows it at once. A pair with a missing pass, or with B not after
# A, fails. -Required and -IfPresent are not used.
#   stdout: one [PASS] / [FAIL] / [SKIP] line
#   stderr: the queue of each named pass
# Exit code: 1 only for FAIL.
param(
    [Parameter(Mandatory = $true)][string]$JsonPath,
    [string[]]$Required = @('GTAO', 'SurfaceCacheAllocate', 'SurfaceCacheSchedule', 'SurfaceCacheTrace',
        'SurfaceCacheEvict'),
    [string[]]$IfPresent = @(),
    [switch]$RequireGraphicsOnly,
    [string[]]$RequireDeclared = @(),
    [string[]]$DeclaredIfPresent = @(),
    [string[]]$RequireGraphicsBetween = @(),
    [int]$RuntimeExitCode = 0,
    [string]$Label = 'L2 async-queues'
)

$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
try {
    if ($RuntimeExitCode -eq 5) {
        Write-Output "[SKIP] $Label - missing data or unsupported feature (exit code 5, run Tools\GetSponza.ps1)"
        exit 0
    }
    if ($RuntimeExitCode -ne 0) {
        Write-Output "[FAIL] $Label - Runtime.exe exit code $RuntimeExitCode, see the log"
        exit 1
    }
    if (-not (Test-Path -LiteralPath $JsonPath)) {
        Write-Output "[FAIL] $Label - Runtime.exe wrote no render graph, see the log"
        exit 1
    }
    $json = Get-Content -LiteralPath $JsonPath -Raw -Encoding UTF8 | ConvertFrom-Json
    $passes = @($json.passes)
    if ($RequireGraphicsOnly) {
        $live = @($passes | Where-Object { -not $_.culled })
        $offGraphics = @($live | Where-Object { [string]$_.queue -ne 'Graphics' })
        foreach ($pass in $offGraphics) { [Console]::Error.WriteLine("$($pass.name) : queue $($pass.queue)") }
        # An empty graph would pass without judging anything.
        if ($live.Count -eq 0) {
            Write-Output "[FAIL] $Label - the render graph has no pass that is not culled"
            exit 1
        }
        if ($offGraphics.Count -gt 0) {
            Write-Output "[FAIL] $Label - not on the graphics queue: $(@($offGraphics | ForEach-Object { $_.name }) -join ', ')"
            exit 1
        }
        Write-Output "[PASS] $Label - all $($live.Count) passes run on the graphics queue"
        exit 0
    }
    # powershell -File passes "A,B" as one string, not as an array.
    $RequireDeclared = @($RequireDeclared | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
    $DeclaredIfPresent = @($DeclaredIfPresent | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
    if ($RequireDeclared.Count -gt 0 -or $DeclaredIfPresent.Count -gt 0) {
        $accesses = @($json.accesses)
        $problems = @()
        $found = @()
        foreach ($name in @($RequireDeclared) + @($DeclaredIfPresent)) {
            if (@($passes | Where-Object { $_.name -eq $name }).Count -eq 0) {
                [Console]::Error.WriteLine("$name : not in the graph")
                if ($RequireDeclared -contains $name) { $problems += "$name is not in the graph" }
                continue
            }
            $count = @($accesses | Where-Object { $_.pass -eq $name }).Count
            [Console]::Error.WriteLine("$name : $count accesses")
            $found += "$name=$count"
            if ($count -eq 0) { $problems += "$name declares no access" }
        }
        $summary = $found -join ', '
        if ($problems.Count -gt 0) {
            Write-Output "[FAIL] $Label - $($problems -join '; ') ($summary)"
            exit 1
        }
        # No named pass in the graph would pass without judging anything.
        if ($found.Count -eq 0) {
            Write-Output "[FAIL] $Label - none of the named passes is in the graph"
            exit 1
        }
        Write-Output "[PASS] $Label - the passes declare their reads and writes ($summary)"
        exit 0
    }
    $RequireGraphicsBetween = @($RequireGraphicsBetween | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
    if ($RequireGraphicsBetween.Count -gt 0) {
        $names = @($passes | ForEach-Object { [string]$_.name })
        $problems = @()
        $found = @()
        foreach ($pair in $RequireGraphicsBetween) {
            $ends = @($pair -split ':')
            if ($ends.Count -ne 2 -or -not $ends[0] -or -not $ends[1]) {
                $problems += "'$pair' is not in the form A:B"
                continue
            }
            $first = [Array]::IndexOf($names, $ends[0])
            $second = if ($first -ge 0) { [Array]::IndexOf($names, $ends[1], $first + 1) } else { -1 }
            if ($first -lt 0) {
                $problems += "$($ends[0]) is not in the graph"
                continue
            }
            if ($second -lt 0) {
                $problems += "$($ends[1]) is not in the graph after $($ends[0])"
                continue
            }
            $between = @()
            for ($i = $first + 1; $i -lt $second; $i++) {
                if (-not $passes[$i].culled -and [string]$passes[$i].queue -eq 'Graphics') { $between += $names[$i] }
            }
            [Console]::Error.WriteLine("$pair : $($between -join ', ')")
            $found += "$pair=$($between.Count)"
            if ($between.Count -eq 0) { $problems += "no graphics pass between $($ends[0]) and $($ends[1])" }
        }
        $summary = $found -join ', '
        if ($problems.Count -gt 0) {
            Write-Output "[FAIL] $Label - $($problems -join '; ') ($summary)"
            exit 1
        }
        Write-Output "[PASS] $Label - graphics passes run between each pair ($summary)"
        exit 0
    }
    $problems = @()
    $found = @()
    foreach ($name in @($Required) + @($IfPresent)) {
        $pass = $passes | Where-Object { $_.name -eq $name } | Select-Object -First 1
        if ($null -eq $pass) {
            [Console]::Error.WriteLine("$name : not in the graph")
            if ($Required -contains $name) { $problems += "$name is not in the graph" }
            continue
        }
        [Console]::Error.WriteLine("$name : queue $($pass.queue), culled $($pass.culled)")
        $found += "$name=$($pass.queue)"
        if ([string]$pass.queue -ne 'Compute') { $problems += "$name runs on $($pass.queue)" }
    }
    $summary = $found -join ', '
    if ($problems.Count -gt 0) {
        Write-Output "[FAIL] $Label - $($problems -join '; ') ($summary)"
        exit 1
    }
    Write-Output "[PASS] $Label - the passes run on the compute queue ($summary) (FR-RG-08)"
    exit 0
} catch {
    Write-Output "[FAIL] $Label - $($_.Exception.Message)"
    exit 1
}
