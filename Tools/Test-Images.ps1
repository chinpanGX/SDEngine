# Run the visual tests only, with an optional name filter.
# ASCII only: Windows PowerShell 5.1 reads a UTF-8 file without BOM as the ANSI code page.
#
#   pwsh -NoProfile -File Tools\Test-Images.ps1                                all visual items of this repository
#   pwsh -NoProfile -File Tools\Test-Images.ps1 -Filter '^aa/'                 only the items whose name matches the regex
#   pwsh -NoProfile -File Tools\Test-Images.ps1 -WorkTree <worktree> [-Configuration Release]
#   pwsh -NoProfile -File Tools\Test-Images.ps1 -RefreshCandidates       also replace CHANGED candidates by the new images
#   pwsh -NoProfile -File Tools\Test-Images.ps1 -Determinism [-Filter ..] capture every item twice and compare the two captures
#
# Runtime.exe and VisualCapture.exe must be built first (Tools\sd.ps1 build -Project Runtime, VisualCapture).
# This script does not build.
# Visual test items are Tests/Scenes/visual/<feature>/<item>.json. Per item, VisualCapture.exe
# draws the set (off, on, adjust) on the editor path (it starts Runtime.exe --editor and asks for CaptureFrame) into
# Build\visual\<feature>\<item>\, then Runtime.exe --visual-item --visual-images compares each image with
# Tests/Images/Visual/<feature>/<item>/ (VRT, tolerances in Tests/tolerances.json) and checks that the measured
# region responds to the parameter. The line shows both: "vrt pass, response pass".
# The items of editor/ (kind "editor") are images of editor panels: VisualCapture.exe draws the panel with WPF and
# does not start Runtime.exe. They have no response check, so the line shows only "vrt pass".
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
# -Determinism does not judge against the golden images. Per item, VisualCapture.exe runs twice (each image is drawn by
# its own Runtime.exe process both times) into Build\determinism\first and Build\determinism\second, and every image
# of the first capture must be identical, pixel by pixel, to the same image of the second one: PASS or FAIL only.
# A FAIL line carries the worst image with its mean absolute error and max error (0-255 scale), so the size of the
# difference is on record. Results go to Build\determinism-results.txt, the capture output to Build\determinism-log.txt.
# Exit code: 0 = no FAIL, 1 = at least one FAIL, 2 = could not start.
param(
    [string]$WorkTree = (Split-Path -Parent $PSScriptRoot),
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug',
    # x64: runs Build\x64\bin\<Configuration>\Runtime.exe against the same golden images as ARM64.
    # Results and the log go to Build\x64.
    [ValidateSet('ARM64', 'x64')][string]$Platform = 'ARM64',
    [string]$Filter = '',
    [switch]$RefreshCandidates,
    [switch]$Determinism
)

$ErrorActionPreference = 'Stop'
$buildDir = Join-Path $WorkTree 'Build'
if ($Platform -eq 'x64') { $buildDir = Join-Path $buildDir 'x64' }
$exe = Join-Path $buildDir "bin\$Configuration\Runtime.exe"
$resultPath = Join-Path $buildDir $(if ($Determinism) { 'determinism-results.txt' } else { 'image-results.txt' })
$logPath = Join-Path $buildDir $(if ($Determinism) { 'determinism-log.txt' } else { 'image-log.txt' })
if ($Determinism -and $RefreshCandidates) { Write-Host '-Determinism does not touch the candidates, so it cannot be combined with -RefreshCandidates'; exit 2 }
# The golden images and their candidates come from ARM64 only; x64 is compared against them and never replaces them.
if ($Platform -eq 'x64' -and $RefreshCandidates) { Write-Host '-RefreshCandidates is for ARM64 only (x64 uses the ARM64 golden images)'; exit 2 }
if (-not (Test-Path -LiteralPath $exe)) { Write-Host "Runtime.exe not found: $exe (build it first)"; exit 2 }
# Runtime.exe loads the script DLL of the project (Time Of Day). Library\ScriptAssemblies is shared by Debug and Release, so it is rebuilt for this configuration.
if ($Platform -ne 'x64') {
    & pwsh -NoProfile -File (Join-Path $PSScriptRoot 'Build-Scripts.ps1') -WorkTree $WorkTree -Configuration $Configuration | Write-Host
    if ($LASTEXITCODE -ne 0) { Write-Host 'The script build failed (build Editor.Cli and Runtime first)'; exit 2 }
}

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

# The MToon visual items point at generated model variants (Samples/Demo/Assets/VisualTests/Data/Generated/Mtoon, not tracked), so a fresh
# worktree gets them here. Without them the capture of these items fails.
if (@($visualItems | Where-Object { @($_.Item.capture.asset_roots) -like '*Generated/Mtoon*' }).Count -gt 0) {
    & pwsh -NoProfile -File (Join-Path $WorkTree 'Tools\Make-VisualMtoonVariants.ps1') *> $null
}

# Mean absolute error and max error (0-255 scale, all channels) between two PNG files, or $null when the sizes differ.
function Measure-ImageDifference([string]$First, [string]$Second) {
    Add-Type -AssemblyName System.Drawing
    $pixels = foreach ($path in $First, $Second) {
        $bitmap = [System.Drawing.Bitmap]::new($path)
        try {
            $data = $bitmap.LockBits([System.Drawing.Rectangle]::new(0, 0, $bitmap.Width, $bitmap.Height), 'ReadOnly', 'Format32bppArgb')
            $bytes = [byte[]]::new($data.Stride * $bitmap.Height)
            [Runtime.InteropServices.Marshal]::Copy($data.Scan0, $bytes, 0, $bytes.Length)
            $bitmap.UnlockBits($data)
            , $bytes
        }
        finally { $bitmap.Dispose() }
    }
    $one = $pixels[0]; $two = $pixels[1]
    if ($one.Length -ne $two.Length) { return $null }
    $sum = 0L; $max = 0
    for ($index = 0; $index -lt $one.Length; $index++) {
        $difference = [Math]::Abs($one[$index] - $two[$index])
        if ($difference) { $sum += $difference; if ($difference -gt $max) { $max = $difference } }
    }
    [pscustomobject]@{ Mean = $sum / $one.Length; Max = $max }
}

# Compares the images of two captures of one item. Returns the note of the result line; it starts with
# "identical" only when every image of both captures is the same.
function Compare-Captures([string]$First, [string]$Second) {
    $names = @(Get-ChildItem -LiteralPath $First -Filter *.png | ForEach-Object Name)
    $missing = @(Compare-Object $names @(Get-ChildItem -LiteralPath $Second -Filter *.png | ForEach-Object Name) | ForEach-Object InputObject)
    if ($names.Count -eq 0 -or $missing.Count -gt 0) { return "the two captures do not hold the same images: $($missing -join ', ')" }
    $worst = $null; $differing = 0
    foreach ($file in $names) {
        $one = Join-Path $First $file; $two = Join-Path $Second $file
        # The PNG writer is deterministic, so equal files mean equal pixels and only unequal files are decoded.
        if ((Get-FileHash -LiteralPath $one).Hash -eq (Get-FileHash -LiteralPath $two).Hash) { continue }
        $measured = Measure-ImageDifference $one $two
        if (-not $measured) { return "$file has a different size in the two captures" }
        if ($measured.Max -eq 0) { continue }
        $differing++
        if (-not $worst -or $measured.Max -gt $worst.Max -or ($measured.Max -eq $worst.Max -and $measured.Mean -gt $worst.Mean)) {
            $worst = [pscustomobject]@{ File = $file; Mean = $measured.Mean; Max = $measured.Max }
        }
    }
    if ($differing -eq 0) { return "identical ($($names.Count) images)" }
    $mean = $worst.Mean.ToString('F4', [Globalization.CultureInfo]::InvariantCulture)
    "$differing of $($names.Count) images differ, worst $($worst.File): mean $mean/255, max $($worst.Max)/255"
}

New-Item -ItemType Directory -Force (Split-Path $resultPath) | Out-Null
$results = New-Object System.Collections.Generic.List[string]
$log = New-Object System.Collections.Generic.List[string]
$counts = if ($Determinism) { [ordered]@{ PASS = 0; FAIL = 0 } } else { [ordered]@{ PASS = 0; FAIL = 0; CHANGED = 0; NEW = 0; STALE = 0; SKIP = 0 } }
$started = Get-Date

Push-Location $WorkTree
try {
    foreach ($visual in $visualItems) {
        $name = $visual.Name
        if ($Determinism) {
            $note = $null
            $folders = foreach ($round in 'first', 'second') {
                $folder = Join-Path $buildDir "determinism\$round\$name"
                # Images of an earlier run must not be compared when the capture fails.
                if (Test-Path -LiteralPath $folder) { Remove-Item -LiteralPath $folder -Recurse }
                $captureOutput = @(& $captureExe $visual.Path $folder 2>&1 | ForEach-Object { "$_" })
                $log.Add("==== determinism $name $round capture (exit code $LASTEXITCODE)")
                $log.AddRange([string[]]$captureOutput)
                if ($LASTEXITCODE -ne 0) { $note = "$round capture failed, exit code $LASTEXITCODE"; break }
                $folder
            }
            if (-not $note) { $note = Compare-Captures $folders[0] $folders[1] }
            $kind = if ($note -like 'identical*') { 'PASS' } else { 'FAIL' }
            $counts[$kind]++
            $results.Add("[$kind] determinism $name - $note")
            Write-Host $results[$results.Count - 1]
            continue
        }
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
            $note = "vrt $($report.vrt)"
            if ($report.response -ne 'none') { $note = "$note, response $($report.response)" }
            if ($report.response -notin 'pass', 'none' -or $report.debug_layer_messages -gt 0) { $kind = 'FAIL' }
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
