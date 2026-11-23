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
    'Tools/AssetConvert/bvh_to_vrma.py',
    'Tools/AssetConvert/bvhlib.py',
    'Tools/AssetConvert/tpose_fit.py',
    'Tools/AssetConvert/source/dataset-1_walk_normal_002.bvh'
)
foreach ($file in $requiredFiles) {
    if (-not (Test-Path -LiteralPath (Join-Path $RepoRoot $file) -PathType Leaf)) {
        $problems.Add("missing file: $file")
    }
}
$sourceDir = Join-Path $RepoRoot 'Tools/AssetConvert/source'
if (-not (Test-Path -LiteralPath $sourceDir -PathType Container) -or
    -not (Get-ChildItem -LiteralPath $sourceDir -File -Filter 'LICENSE*' -ErrorAction SilentlyContinue)) {
    $problems.Add('missing LICENSE in Tools/AssetConvert/source')
}

# 43_assets 3.1: folders that must contain glTF models
foreach ($folder in @('Assets/Environment/KayKit/Forest', 'Assets/Environment/KayKit/CityBuilderBits')) {
    $path = Join-Path $RepoRoot $folder
    $gltfs = @()
    if (Test-Path -LiteralPath $path -PathType Container) {
        $gltfs = @(Get-ChildItem -LiteralPath $path -Recurse -File -Filter *.gltf)
    }
    if ($gltfs.Count -eq 0) {
        $problems.Add("missing glTF folder: $folder")
        continue
    }
    # External buffers and textures referenced by each glTF must exist (data: URIs are embedded).
    foreach ($gltf in $gltfs) {
        $rel = $gltf.FullName.Substring($RepoRoot.TrimEnd('\', '/').Length + 1).Replace('\', '/')
        try {
            $json = Get-Content -LiteralPath $gltf.FullName -Raw -Encoding UTF8 | ConvertFrom-Json
        } catch {
            $problems.Add("unreadable glTF: $rel")
            continue
        }
        $uris = @()
        foreach ($item in @($json.buffers) + @($json.images)) {
            if ($item -and $item.uri) { $uris += [string]$item.uri }
        }
        foreach ($uri in $uris) {
            if ($uri -like 'data:*') { continue }
            $refPath = Join-Path $gltf.DirectoryName ([System.Uri]::UnescapeDataString($uri))
            if (-not (Test-Path -LiteralPath $refPath -PathType Leaf)) {
                $problems.Add("missing glTF reference: $($rel | Split-Path -Parent | ForEach-Object { $_.Replace('\', '/') })/$uri (from $rel)")
            }
        }
    }
}
# 43_assets 3.4: license, README row and NOTICE checks (FR-AST-02).
# Asset folders = the "place" column of 3.1. Add the idle motion folder after it is placed (D-AST-09).
$assetFolders = @(
    'Assets/Characters/VRM1_Constraint_Twist_Sample',
    'Assets/Environment/KayKit/Forest',
    'Assets/Environment/KayKit/CityBuilderBits',
    'Assets/Motions/Walk'
)
$readmePath = Join-Path $RepoRoot 'README.md'
$readmeLinks = @()
if (Test-Path -LiteralPath $readmePath -PathType Leaf) {
    $readmeLinks = @(Get-Content -LiteralPath $readmePath -Encoding UTF8 |
        Select-String -Pattern '\]\(([^)]+)\)' -AllMatches |
        ForEach-Object { $_.Matches } | ForEach-Object { $_.Groups[1].Value })
} else {
    $problems.Add('missing file: README.md')
}
foreach ($folder in $assetFolders) {
    $path = Join-Path $RepoRoot $folder
    $licenses = @()
    if (Test-Path -LiteralPath $path -PathType Container) {
        $licenses = @(Get-ChildItem -LiteralPath $path -File | Where-Object { $_.Name -like 'LICENSE*' })  # -like is case-insensitive
    }
    if ($licenses.Count -eq 0) { $problems.Add("(2) no LICENSE* file: $folder") }
    if (-not ($readmeLinks | Where-Object { $_ -eq $folder -or $_.StartsWith("$folder/") })) {
        $problems.Add("(3) no row linking to the folder in README.md: $folder")
    }
    $isNonCommercial = $licenses | Where-Object {
        Select-String -LiteralPath $_.FullName -Pattern 'Attribution-NonCommercial|CC BY-NC' -Quiet
    }
    if ($isNonCommercial -and -not (Test-Path -LiteralPath (Join-Path $path 'NOTICE.md') -PathType Leaf)) {
        $problems.Add("(4) CC BY-NC folder without NOTICE.md: $folder")
    }
}

# The idle motion is not placed yet (D-AST-09). Add it here after it is placed and written in 3.1.

$problems | ForEach-Object { Write-Output "[CheckAssets] $_" }
if ($problems.Count -gt 0) { exit 1 }
Write-Output '[CheckAssets] all files, licenses, README rows and NOTICE files of 43_assets 3.1, 3.4 are ok'
exit 0
