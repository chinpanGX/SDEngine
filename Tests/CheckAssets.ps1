# Check that the asset files of 43_assets 3.1 exist (FR-AST-01).
# Works on Windows PowerShell 5.1. Keep this file ASCII only.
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
    'Tools/AssetConvert/README.md',
    'Tools/AssetConvert/source/dataset-1_walk_normal_002.bvh'
)
foreach ($file in $requiredFiles) {
    if (-not (Test-Path -LiteralPath (Join-Path $RepoRoot $file) -PathType Leaf)) {
        $problems.Add("missing file: $file")
    }
}
$sourceDir = Join-Path $RepoRoot 'Tools/AssetConvert/source'
if (-not (Test-Path -LiteralPath $sourceDir -PathType Container) -or
    -not (Get-ChildItem -LiteralPath $sourceDir -Filter 'LICENSE*' -ErrorAction SilentlyContinue)) {
    $problems.Add('missing LICENSE in Tools/AssetConvert/source')
}

# 43_assets 3.1: folders that must contain glTF models
foreach ($folder in @('Assets/Environment/KayKit/Forest', 'Assets/Environment/KayKit/CityBuilderBits')) {
    $path = Join-Path $RepoRoot $folder
    if (-not (Test-Path -LiteralPath $path -PathType Container) -or
        -not (Get-ChildItem -LiteralPath $path -Recurse -Filter *.gltf)) {
        $problems.Add("missing glTF folder: $folder")
    }
}

# The idle motion is not placed yet (D-AST-09). Add it here after it is placed and written in 3.1.

$problems | ForEach-Object { Write-Output "[CheckAssets] $_" }
if ($problems.Count -gt 0) { exit 1 }
Write-Output '[CheckAssets] all files of 43_assets 3.1 exist'
exit 0
