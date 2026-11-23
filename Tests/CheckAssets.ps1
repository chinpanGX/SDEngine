# Asset presence check (43_assets 3.1). Windows PowerShell 5.1 compatible. Messages are ASCII only.
# FR-AST-02 adds the license and credit checks to the same $problems list.
param([string]$RepoRoot = (Split-Path -Parent $PSScriptRoot))
$ErrorActionPreference = 'Stop'
$problems = New-Object System.Collections.Generic.List[string]

# 43_assets 3.1: files that must exist
$requiredFiles = @(
    'Assets/Characters/VRM1_Constraint_Twist_Sample/VRM1_Constraint_Twist_Sample.vrm',
    'Assets/Characters/VRM1_Constraint_Twist_Sample/LICENSE.md',
    'Assets/Motions/Walk/walk_normal_002.vrma',
    'Assets/Motions/Walk/LICENSE.txt',
    'Assets/Motions/Walk/NOTICE.md',
    'Assets/Motions/Idle/idle_loop.vrma',
    'Assets/Motions/Idle/LICENSE.txt',
    'Assets/Motions/Idle/NOTICE.md',
    'Tools/AssetConvert/README.md',
    'Tools/AssetConvert/source/dataset-1_walk_normal_002.bvh'
)
foreach ($file in $requiredFiles) {
    if (-not (Test-Path -LiteralPath (Join-Path $RepoRoot $file) -PathType Leaf)) { $problems.Add("missing file: $file") }
}
if (-not (Get-ChildItem -LiteralPath (Join-Path $RepoRoot 'Tools/AssetConvert/source') -Filter 'LICENSE*' -ErrorAction SilentlyContinue)) {
    $problems.Add('missing LICENSE in Tools/AssetConvert/source')
}
# 43_assets 3.1: folders that must contain glTF models
foreach ($folder in @('Assets/Environment/KayKit/Forest', 'Assets/Environment/KayKit/CityBuilderBits')) {
    $path = Join-Path $RepoRoot $folder
    if (-not (Test-Path -LiteralPath $path -PathType Container) -or -not (Get-ChildItem -LiteralPath $path -Recurse -Filter *.gltf -ErrorAction SilentlyContinue)) {
        $problems.Add("missing glTF folder: $folder")
    }
}

# 43_assets 3.4: license and credit of every asset folder
$assetFolders = @(
    'Assets/Characters/VRM1_Constraint_Twist_Sample', 'Assets/Motions/Walk', 'Assets/Motions/Idle',
    'Assets/Environment/KayKit/Forest', 'Assets/Environment/KayKit/CityBuilderBits'
)
$readmeLinks = @()
$readmePath = Join-Path $RepoRoot 'README.md'
if (Test-Path -LiteralPath $readmePath -PathType Leaf) {
    $readmeLinks = @([regex]::Matches((Get-Content -LiteralPath $readmePath -Raw -Encoding UTF8), '\]\(([^)\s]+)\)') | ForEach-Object { $_.Groups[1].Value })
} else { $problems.Add('missing README.md') }
foreach ($folder in $assetFolders) {
    $path = Join-Path $RepoRoot $folder
    $licenses = @(Get-ChildItem -LiteralPath $path -File -Filter 'LICENSE*' -ErrorAction SilentlyContinue)
    if ($licenses.Count -eq 0) { $problems.Add("(2) no LICENSE file in $folder") }
    if (-not ($readmeLinks | Where-Object { $_ -eq $folder -or $_.StartsWith("$folder/") })) { $problems.Add("(3) no README credit link for $folder") }
    $nonCommercial = $licenses | Select-String -Pattern 'Attribution-NonCommercial|CC BY-NC' -Quiet
    if ($nonCommercial -and -not (Test-Path -LiteralPath (Join-Path $path 'NOTICE.md') -PathType Leaf)) { $problems.Add("(4) no NOTICE.md in non-commercial folder $folder") }
}

$problems | ForEach-Object { Write-Output "[CheckAssets] $_" }
if ($problems.Count -gt 0) { exit 1 }
Write-Output '[CheckAssets] assets of 43_assets 3.1 and 3.4 are in order'
exit 0
