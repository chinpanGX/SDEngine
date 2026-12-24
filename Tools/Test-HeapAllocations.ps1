# Judge the per-frame heap allocations of the scenes of the visual test items.
# ASCII only: Windows PowerShell 5.1 reads a UTF-8 file without BOM as the ANSI code page.
#
#   pwsh -NoProfile -File Tools\Test-HeapAllocations.ps1                       all visual items, Release
#   pwsh -NoProfile -File Tools\Test-HeapAllocations.ps1 -Filter '^pbr/'       only the items whose name matches the regex
#   pwsh -NoProfile -File Tools\Test-HeapAllocations.ps1 -WorkTree <worktree> [-Configuration Debug]
#
# Runtime.exe must be built first (Tools\sd.ps1 build -Project Runtime). This script does not build.
# The scene list is the one of the visual tests: every variant of Tests/Scenes/visual/<feature>/<item>.json
# (the same items and the same filter as Tools\Test-Images.ps1), so adding a visual item adds its scenes here.
# The items of kind "editor" are left out: they are images of editor panels, and no game draws them every frame.
# Each scene runs alone, without the editor: Runtime.exe --scene <.scene> --count-allocations discards the first
# 60 frames, counts the allocations (operator new and ImGui) of the next 600 and prints "allocation_count=N".
# Result kinds, one line per variant:
#   PASS  Release, the count is 0
#   FAIL  Release, the count is not 0 (Runtime.exe prints the call stacks, see the log), or a run without a count
#   INFO  Debug, the count for reference only: the Debug STL of MSVC allocates checking blocks, so it is not judged
#   SKIP  the test data is missing, or the variant is a path traced reference image (not drawn every frame by a game)
# Results go to <WorkTree>\Build\heap-results.txt, the Runtime.exe output of the FAIL lines to Build\heap-log.txt.
# Exit code: 0 = no FAIL, 1 = at least one FAIL, 2 = could not start.
param(
    [string]$WorkTree = (Split-Path -Parent $PSScriptRoot),
    [ValidateSet('Release', 'Debug')][string]$Configuration = 'Release',
    [string]$Filter = ''
)

$ErrorActionPreference = 'Stop'
$WorkTree = (Resolve-Path -LiteralPath $WorkTree).Path
$buildDir = Join-Path $WorkTree 'Build'
$exe = Join-Path $buildDir "bin\$Configuration\Runtime.exe"
$resultPath = Join-Path $buildDir 'heap-results.txt'
$logPath = Join-Path $buildDir 'heap-log.txt'
if (-not (Test-Path -LiteralPath $exe)) { Write-Host "Runtime.exe not found: $exe (build it first)"; exit 2 }
# Runtime.exe loads the script DLL of the project (Time Of Day). Library\ScriptAssemblies is shared by Debug and Release, so it is rebuilt for this configuration.
& pwsh -NoProfile -File (Join-Path $PSScriptRoot 'Build-Scripts.ps1') -WorkTree $WorkTree -Configuration $Configuration | Write-Host
if ($LASTEXITCODE -ne 0) { Write-Host 'The script build failed (build Editor.Cli and Runtime first)'; exit 2 }

$visualRoot = Join-Path $WorkTree 'Tests\Scenes\visual'
$visualItems = @()
if (Test-Path -LiteralPath $visualRoot) {
    $visualItems = @(Get-ChildItem -LiteralPath $visualRoot -Recurse -Filter *.json |
            Where-Object { $_.Name -notlike '*.regions.json' } |
            ForEach-Object { [pscustomobject]@{ Name = "$($_.Directory.Name)/$($_.BaseName)"
                    Item = (Get-Content -Raw -Encoding utf8 $_.FullName | ConvertFrom-Json) } } |
            Where-Object { $_.Item.kind -ne 'editor' -and $_.Name -match $Filter -and ($Filter -or $_.Item.run_only_when_filtered -ne $true) } |
            Sort-Object Name)
}
if ($visualItems.Count -eq 0) { Write-Host "No visual item matches the filter: $Filter"; exit 2 }

# The MToon visual items point at generated model variants (Samples/Demo/Assets/VisualTests/Data/Generated/Mtoon, not tracked), so a fresh
# worktree gets them here. Without them these scenes cannot be read.
if (@($visualItems | Where-Object { @($_.Item.capture.asset_roots) -like '*Generated/Mtoon*' }).Count -gt 0) {
    & pwsh -NoProfile -File (Join-Path $WorkTree 'Tools\Make-VisualMtoonVariants.ps1') *> $null
}

$results = New-Object System.Collections.Generic.List[string]
$log = New-Object System.Collections.Generic.List[string]
$counts = [ordered]@{ PASS = 0; FAIL = 0; INFO = 0; SKIP = 0 }
$started = Get-Date
$invariant = [System.Globalization.CultureInfo]::InvariantCulture

# The scene and the Render Pipeline Asset of an item are paths from the root of the demo project.
$demoProject = Join-Path $WorkTree 'Samples\Demo'
Push-Location $WorkTree
try {
    foreach ($visual in $visualItems) {
        $item = $visual.Item
        foreach ($variant in @($item.variants)) {
            $label = "heap $($visual.Name) $($variant.name)"
            $output = @()
            if ($null -ne $variant.path_tracer_spp) { $kind = 'SKIP'; $note = 'path traced reference image' }
            else {
                # The same size and settings as the capture of this variant, so the counted frame is the one the
                # visual test looks at. A scene file scans all of Assets/, so no asset root is passed.
                # A built-in scene is a name, not a file.
                $arguments = @('--scene', ($variant.builtin_scene ?? (Join-Path $demoProject $variant.scene)), '--count-allocations',
                    '--resolution', "$($item.width ?? 640)x$($item.height ?? 360)")
                $pipeline = $variant.render_pipeline_asset ?? $item.capture.render_pipeline_asset
                if ($pipeline) { $arguments += @('--render-pipeline-asset', (Join-Path $demoProject $pipeline)) }
                if ($null -ne $variant.render_scale) { $arguments += @('--render-scale', ([double]$variant.render_scale).ToString($invariant)) }
                if ($variant.upscaler) { $arguments += @('--upscaler', $variant.upscaler) }
                $output = @(& $exe @arguments 2>&1 | ForEach-Object { "$_" })
                $code = $LASTEXITCODE
                $count = $output | Select-String -Pattern 'allocation_count=(\d+)' | Select-Object -Last 1
                $note = if ($count) { "allocation_count=$($count.Matches[0].Groups[1].Value)" } else { 'no count' }
                if ($code -eq 5) { $kind = 'SKIP'; $note = 'missing test data or unsupported feature' }
                elseif (-not $count -or $code -ne 0) { $kind = 'FAIL'; $note = "$note, exit code $code" }
                elseif ($Configuration -eq 'Debug') { $kind = 'INFO'; $note = "$note (reference only, not judged)" }
                # Runtime.exe already fails a nonzero Release count; this keeps the judgement if that ever changes.
                elseif ($count.Matches[0].Groups[1].Value -ne '0') { $kind = 'FAIL' }
                else { $kind = 'PASS' }
            }
            if ($kind -eq 'FAIL') {
                $log.Add("==== $label ($note)")
                $log.AddRange([string[]]$output)
            }
            $counts[$kind]++
            $results.Add("[$kind] $label - $note")
            Write-Host $results[$results.Count - 1]
        }
    }
}
finally { Pop-Location }

$seconds = [int]((Get-Date) - $started).TotalSeconds
$summary = ($counts.Keys | ForEach-Object { "$_ $($counts[$_])" }) -join ', '
$results.Add("RESULT: $summary ($($visualItems.Count) visual items, ${seconds}s, $Configuration)")
[IO.File]::WriteAllLines($resultPath, $results)
[IO.File]::WriteAllLines($logPath, $log)
Write-Host $results[$results.Count - 1]
if ($counts.FAIL -gt 0) { exit 1 }
exit 0
