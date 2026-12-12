# Run the visual tests only, with an optional name filter.
# ASCII only: Windows PowerShell 5.1 reads a UTF-8 file without BOM as the ANSI code page.
#
#   pwsh -NoProfile -File Tools\Test-Images.ps1                                all visual items of this repository
#   pwsh -NoProfile -File Tools\Test-Images.ps1 -Filter '^aa/'                 only the items whose name matches the regex
#   pwsh -NoProfile -File Tools\Test-Images.ps1 -WorkTree <worktree> [-Configuration Release]
#   pwsh -NoProfile -File Tools\Test-Images.ps1 -RefreshCandidates       also replace CHANGED candidates by the new images
#
# Runtime.exe and VisualCapture.exe must be built first (Tools\sd.ps1 build -Project Runtime, VisualCapture).
# This script does not build.
# Visual test items are Tests/Scenes/visual/<feature>/<item>.json. Per item, VisualCapture.exe
# draws the set (off, on, adjust) on the editor path (it starts Runtime.exe --editor and asks for CaptureFrame) into
# Build\visual\<feature>\<item>\, then Runtime.exe --visual-item --visual-images compares each image with
# Tests/Images/Visual/<feature>/<item>/ (VRT, tolerances in Tests/tolerances.json) and checks that the measured
# region responds to the parameter. The line shows both: "vrt pass, response pass".
# Result kinds:
#   PASS     the images are within the tolerances and the response check passed
#   FAIL     an approved image differs, the response check failed, Debug Layer messages, a failed capture, or a crash
#   CHANGED  an item not approved yet differs from its candidates (does not stop a merge, listed for the user).
#            With -RefreshCandidates the old candidates are deleted and drawn again, so the user reviews the new images.
#   NEW      the candidates were missing, so Runtime.exe wrote them as candidates waiting for approval
#   STALE    the GPU or driver differs from the manifest entry (Tests/Images/Visual/manifest.json)
#   SKIP     the test data is missing
# The filter is matched against <feature>/<item>.
# Results go to <WorkTree>\Build\image-results.txt, the Runtime.exe output to Build\image-log.txt.
# Exit code: 0 = no FAIL, 1 = at least one FAIL, 2 = could not start.
param(
    [string]$WorkTree = (Split-Path -Parent $PSScriptRoot),
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug',
    # x64: runs Build\x64\bin\<Configuration>\Runtime.exe against the same golden images as ARM64.
    # Results and the log go to Build\x64.
    [ValidateSet('ARM64', 'x64')][string]$Platform = 'ARM64',
    [string]$Filter = '',
    [switch]$RefreshCandidates
)

$ErrorActionPreference = 'Stop'
$buildDir = Join-Path $WorkTree 'Build'
if ($Platform -eq 'x64') { $buildDir = Join-Path $buildDir 'x64' }
$exe = Join-Path $buildDir "bin\$Configuration\Runtime.exe"
$resultPath = Join-Path $buildDir 'image-results.txt'
$logPath = Join-Path $buildDir 'image-log.txt'
# The golden images and their candidates come from ARM64 only; x64 is compared against them and never replaces them.
if ($Platform -eq 'x64' -and $RefreshCandidates) { Write-Host '-RefreshCandidates is for ARM64 only (x64 uses the ARM64 golden images)'; exit 2 }
if (-not (Test-Path -LiteralPath $exe)) { Write-Host "Runtime.exe not found: $exe (build it first)"; exit 2 }

# Visual test items: one JSON per item in Tests/Scenes/visual/<feature>/ (the name is <feature>/<item>), so adding
# a file adds an item. An item with run_only_when_filtered (it exists to show a FAIL) runs only with a filter.
$visualRoot = Join-Path $WorkTree 'Tests\Scenes\visual'
$visualItems = @()
if (Test-Path -LiteralPath $visualRoot) {
    $visualItems = @(Get-ChildItem -LiteralPath $visualRoot -Recurse -Filter *.json |
            Where-Object { $_.Name -notlike '*.regions.json' } |
            ForEach-Object { [pscustomobject]@{ Name = "$($_.Directory.Name)/$($_.BaseName)"; Path = $_.FullName
                    Item = (Get-Content -Raw -Encoding utf8 $_.FullName | ConvertFrom-Json) } } |
            Where-Object { $_.Name -match $Filter -and ($Filter -or $_.Item.run_only_when_filtered -ne $true) } |
            Sort-Object Name)
}
if ($visualItems.Count -eq 0) { Write-Host "No visual item matches the filter: $Filter"; exit 2 }
$captureExe = Join-Path $WorkTree "Build\visualcapture\$Configuration\VisualCapture.exe"
if (-not (Test-Path -LiteralPath $captureExe)) { Write-Host "VisualCapture.exe not found: $captureExe (build it first)"; exit 2 }

# The MToon visual items point at generated model variants (Tests/Data/Generated/Mtoon, not tracked), so a fresh
# worktree gets them here. Without them the capture of these items fails.
if (@($visualItems | Where-Object { @($_.Item.capture.asset_roots) -like '*Generated/Mtoon*' }).Count -gt 0) {
    & pwsh -NoProfile -File (Join-Path $WorkTree 'Tools\Make-VisualMtoonVariants.ps1') *> $null
}

New-Item -ItemType Directory -Force (Split-Path $resultPath) | Out-Null
$results = New-Object System.Collections.Generic.List[string]
$log = New-Object System.Collections.Generic.List[string]
$counts = [ordered]@{ PASS = 0; FAIL = 0; CHANGED = 0; NEW = 0; STALE = 0; SKIP = 0 }
$started = Get-Date

Push-Location $WorkTree
try {
    foreach ($visual in $visualItems) {
        $name = $visual.Name
        $imageDirectory = Join-Path $WorkTree "Build\visual\$name"
        $pngDirectory = Join-Path $WorkTree "Tests\Images\Visual\$name"
        $reportPath = Join-Path $WorkTree "Build\visual\$name.json"
        # The report of an earlier run must not be read as the result of a run that crashed.
        $run = {
            if (Test-Path -LiteralPath $reportPath) { Remove-Item -LiteralPath $reportPath }
            @(& $exe --visual-item $visual.Path --visual-images $imageDirectory 2>&1 | ForEach-Object { "$_" })
        }
        $readReport = { if (Test-Path -LiteralPath $reportPath) { Get-Content -Raw -Encoding utf8 $reportPath | ConvertFrom-Json } }
        # Images of an earlier run must not be judged when the capture fails.
        if (Test-Path -LiteralPath $imageDirectory) { Remove-Item -LiteralPath $imageDirectory -Recurse }
        $captureOutput = @(& $captureExe $visual.Path $imageDirectory 2>&1 | ForEach-Object { "$_" })
        $captureCode = $LASTEXITCODE
        $log.Add("==== visual $name capture (exit code $captureCode)")
        $log.AddRange([string[]]$captureOutput)
        if ($captureCode -ne 0) {
            if (Test-Path -LiteralPath $reportPath) { Remove-Item -LiteralPath $reportPath }
            $counts['FAIL']++
            $results.Add("[FAIL] visual $name - capture failed, exit code $captureCode")
            Write-Host $results[$results.Count - 1]
            continue
        }
        $output = & $run
        $code = $LASTEXITCODE
        $report = & $readReport
        $refreshed = $false
        if ($RefreshCandidates -and $report -and $report.vrt -eq 'fail' -and $report.approved -ne $true -and $report.debug_layer_messages -eq 0) {
            # A set is approved as one, so all its candidates are drawn again.
            $log.Add("==== visual $name (exit code $code, candidates replaced)")
            $log.AddRange([string[]]$output)
            Remove-Item -LiteralPath $pngDirectory -Recurse
            $output = & $run
            $code = $LASTEXITCODE
            $report = & $readReport
            $refreshed = $true
        }
        $log.Add("==== visual $name (exit code $code)")
        $log.AddRange([string[]]$output)
        if ($code -eq 5) { $kind = 'SKIP'; $note = 'missing test data' }
        elseif (-not $report) { $kind = 'FAIL'; $note = "exit code $code" }
        else {
            $note = "vrt $($report.vrt), response $($report.response)"
            if ($report.response -ne 'pass' -or $report.debug_layer_messages -gt 0) { $kind = 'FAIL' }
            elseif ($report.vrt -eq 'fail') { $kind = if ($report.approved -eq $true -or $refreshed) { 'FAIL' } else { 'CHANGED' } }
            elseif ($refreshed) { $kind = 'CHANGED'; $note = "$note, candidates replaced" }
            elseif ($report.vrt -eq 'new') { $kind = 'NEW' }
            elseif ($report.vrt -eq 'stale') { $kind = 'STALE' }
            elseif ($code -eq 0) { $kind = 'PASS' }
            else { $kind = 'FAIL'; $note = "$note, exit code $code" }
            if ($report.debug_layer_messages -gt 0) { $note = "$note, Debug Layer messages" }
        }
        $counts[$kind]++
        $results.Add("[$kind] visual $name - $note")
        Write-Host $results[$results.Count - 1]
    }
}
finally { Pop-Location }

$seconds = [int]((Get-Date) - $started).TotalSeconds
$summary = ($counts.Keys | ForEach-Object { "$_ $($counts[$_])" }) -join ', '
$results.Add("RESULT: $summary ($($visualItems.Count) visual items, ${seconds}s, $Configuration$(if ($Platform -eq 'x64') { ', x64' }))")
[IO.File]::WriteAllLines($resultPath, $results)
[IO.File]::WriteAllLines($logPath, $log)
Write-Host $results[$results.Count - 1]
if ($counts.FAIL -gt 0) { exit 1 }
exit 0
