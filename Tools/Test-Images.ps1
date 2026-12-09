# Run the L2 image tests only (compare Runtime.exe against Tests/Images/*.png), with an optional name filter.
# ASCII only: Windows PowerShell 5.1 reads a UTF-8 file without BOM as the ANSI code page.
#
#   pwsh -NoProfile -File Tools\Test-Images.ps1                                all images of this repository
#   pwsh -NoProfile -File Tools\Test-Images.ps1 -Filter '^test_taa'            only the names that match the regex
#   pwsh -NoProfile -File Tools\Test-Images.ps1 -WorkTree <worktree> [-Configuration Release]
#   pwsh -NoProfile -File Tools\Test-Images.ps1 -RefreshCandidates       also replace CHANGED candidates by the new image
#
# Runtime.exe must be built first (Tools\sd.ps1 build -Project Runtime). This script does not build.
# Result kinds:
#   PASS     within the tolerances of Tests/tolerances.json
#   FAIL     an approved image differs, or any image has Debug Layer messages, crashed, or got bad arguments
#   CHANGED  an image not approved yet differs from its candidate (does not stop a merge, listed for the user).
#            With -RefreshCandidates the old candidate is deleted and drawn again, so the user reviews the new image.
#   NEW      the PNG was missing, so Runtime.exe wrote it as a candidate waiting for approval
#   STALE    the GPU or driver differs from the manifest entry
#   SKIP     needs raytracing on a machine without it, or the test data is missing
# Visual test items (Tests/Scenes/visual/<feature>/<item>.json) run after the images. Per item, VisualCapture.exe
# draws the set (off, on, adjust) on the editor path (it starts Runtime.exe --editor and asks for CaptureFrame) into
# Build\visual\<feature>\<item>\, then Runtime.exe --visual-item --visual-images compares each image with
# Tests/Images/Visual/<feature>/<item>/ (VRT) and checks that the measured region responds to the parameter.
# The line shows both: "vrt pass, response pass". A failed capture is FAIL.
# A failed response check is always FAIL. The filter is matched against <feature>/<item>.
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
$manifestPath = Join-Path $WorkTree 'Tests\Images\manifest.json'
$resultPath = Join-Path $buildDir 'image-results.txt'
$logPath = Join-Path $buildDir 'image-log.txt'
# The golden images and their candidates come from ARM64 only; x64 is compared against them and never replaces them.
if ($Platform -eq 'x64' -and $RefreshCandidates) { Write-Host '-RefreshCandidates is for ARM64 only (x64 uses the ARM64 golden images)'; exit 2 }
if (-not (Test-Path -LiteralPath $exe)) { Write-Host "Runtime.exe not found: $exe (build it first)"; exit 2 }

# Read before any run: Runtime.exe rewrites the manifest when it writes a new candidate.
$images = (Get-Content -Raw -Encoding utf8 $manifestPath | ConvertFrom-Json).images
$names = @($images.PSObject.Properties | Where-Object { $_.Value.kind -ne 'reference' } | ForEach-Object Name |
        Where-Object { $_ -match $Filter })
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
if ($names.Count -eq 0 -and $visualItems.Count -eq 0) { Write-Host "No image matches the filter: $Filter"; exit 2 }
$captureExe = Join-Path $WorkTree "Build\visualcapture\$Configuration\VisualCapture.exe"
if ($visualItems.Count -gt 0 -and -not (Test-Path -LiteralPath $captureExe)) { Write-Host "VisualCapture.exe not found: $captureExe (build it first)"; exit 2 }

# Same environment check as RunTests.bat, so that a machine without raytracing gets SKIP and not FAIL.
$rtSkipReason = ''
$osBuild = [Environment]::OSVersion.Version.Build
if ($osBuild -lt 22000) { $rtSkipReason = "OS build $osBuild is older than Windows 11 (22000)" }
$tier = (@(& $exe --print-environment 2>$null) | Where-Object { $_ -like 'raytracing_tier=*' } | Select-Object -First 1)
$tierValue = 0
if ($tier -match '=(\d+)\.(\d+)') { $tierValue = [int]$Matches[1] * 10 + [int]$Matches[2] }
if (-not $rtSkipReason -and $tierValue -lt 11) { $rtSkipReason = "RaytracingTier '$tier' is below 1.1" }
if ($env:SDENGINE_FORCE_NO_RAYTRACING -eq '1') { $rtSkipReason = 'SDENGINE_FORCE_NO_RAYTRACING=1' }

# The toon outline scenes use model variants that are generated, not tracked.
& pwsh -NoProfile -File (Join-Path $WorkTree 'Tools\Make-ToonOutlineVariants.ps1') *> $null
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
    foreach ($name in $names) {
        $entry = $images.$name
        $png = Join-Path $WorkTree "Tests\Images\$name.png"
        if ($entry.requires_raytracing -eq $true -and $rtSkipReason) {
            $kind = 'SKIP'; $note = "needs raytracing: $rtSkipReason"
        }
        else {
            $hadPng = Test-Path -LiteralPath $png
            $scene = if ($entry.scene) { $entry.scene } else { $name }
            $sceneArgs = @($entry.args | Where-Object { $null -ne $_ } | ForEach-Object { "$_" })
            $run = { @(& $exe --scene $scene --frames 1 @sceneArgs --compare $png --debug-layer --gpu-validation 2>&1 | ForEach-Object { "$_" }) }
            $output = & $run
            $code = $LASTEXITCODE
            $refreshed = $false
            $unapprovedDiff = $code -eq 1 -and $entry.approved -ne $true -and $hadPng -and -not (($output -join "`n") -match 'debug_layer_messages=[1-9]')
            if ($RefreshCandidates -and $unapprovedDiff) {
                # Without a PNG, Runtime.exe writes the new image as the candidate and keeps the manifest args.
                $log.Add("==== $name (exit code $code, candidate replaced)")
                $log.AddRange([string[]]$output)
                Remove-Item -LiteralPath $png
                $output = & $run
                $code = $LASTEXITCODE
                $refreshed = $code -eq 4
                # A failed redraw must show as FAIL, not as CHANGED.
                $unapprovedDiff = $false
            }
            $log.Add("==== $name (exit code $code)")
            $log.AddRange([string[]]$output)
            $debugMessages = ($output -join "`n") -match 'debug_layer_messages=[1-9]'
            $note = "exit code $code"
            if ($code -eq 0) { $kind = 'PASS'; $note = '' }
            elseif ($code -eq 4 -and (-not $hadPng -or $refreshed)) { $kind = if ($refreshed) { 'CHANGED' } else { 'NEW' }; if ($refreshed) { $note = 'candidate replaced' } }
            elseif ($code -eq 5) { $kind = 'SKIP'; $note = 'missing test data' }
            elseif ($code -eq 4) { $kind = 'STALE' }
            elseif ($unapprovedDiff -and -not $refreshed) { $kind = 'CHANGED' }
            else { $kind = 'FAIL' }
            if ($debugMessages) { $note = "$note, Debug Layer messages" }
            $line = @($output | Where-Object { $_ -match 'compare: scene=' } | Select-Object -Last 1)
            if ($line.Count -gt 0 -and $line[0] -match 'mean_absolute_error=\S+ \((\S+)/255\) max_error=\S+ \((\S+)/255\)') {
                $note = "$note, mean $($Matches[1])/255 max $($Matches[2])/255".TrimStart(', ')
            }
        }
        $counts[$kind]++
        $results.Add(("[{0}] image {1}{2}" -f $kind, $name, $(if ($note) { " - $note" } else { '' })).TrimEnd())
        Write-Host $results[$results.Count - 1]
    }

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
$results.Add("RESULT: $summary ($($names.Count) images, $($visualItems.Count) visual items, ${seconds}s, $Configuration$(if ($Platform -eq 'x64') { ', x64' }))")
[IO.File]::WriteAllLines($resultPath, $results)
[IO.File]::WriteAllLines($logPath, $log)
Write-Host $results[$results.Count - 1]
if ($counts.FAIL -gt 0) { exit 1 }
exit 0
