# Check that the asset files of 43_assets 3.1 exist (FR-AST-01).
# Works on Windows PowerShell 5.1. Keep this file ASCII only.
param([string]$RepoRoot = (Split-Path -Parent $PSScriptRoot))
$ErrorActionPreference = 'Stop'
$problems = New-Object System.Collections.Generic.List[string]

# 43_assets 3.1: files that must exist
$requiredFiles = @(
    'Samples/Demo/Assets/Characters/VRM1_Constraint_Twist_Sample/VRM1_Constraint_Twist_Sample.vrm',
    'Samples/Demo/Assets/Characters/VRM1_Constraint_Twist_Sample/LICENSE.md',
    'Samples/Demo/Assets/Motions/Walk/walk_normal_002.vrma',
    'Samples/Demo/Assets/Motions/Walk/LICENSE.txt',
    'Samples/Demo/Assets/Motions/Walk/NOTICE.md',
    'Samples/Demo/Assets/Motions/Idle/idle_loop.vrma',
    'Samples/Demo/Assets/Motions/Idle/LICENSE.txt',
    'Samples/Demo/Assets/Motions/Idle/NOTICE.md',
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
foreach ($folder in @('Samples/Demo/Assets/Environment/KayKit/Forest', 'Samples/Demo/Assets/Environment/KayKit/CityBuilderBits')) {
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
# Asset folders = the "place" column of 3.1. The idle motion folder was added after it was placed (D-AST-13).
$assetFolders = @(
    'Samples/Demo/Assets/Characters/VRM1_Constraint_Twist_Sample',
    'Samples/Demo/Assets/Environment/KayKit/Forest',
    'Samples/Demo/Assets/Environment/KayKit/CityBuilderBits',
    'Samples/Demo/Assets/Motions/Walk',
    'Samples/Demo/Assets/Motions/Idle'
)
$readmePath = Join-Path $RepoRoot 'README.md'
$readmeLinks = @()   # normalized link targets (array of path segments)
if (Test-Path -LiteralPath $readmePath -PathType Leaf) {
    # Only data rows of the table in the section "credits and licenses" (heading is matched by escapes to keep this file ASCII).
    $headingText = [regex]::Unescape('\u8CC7\u6750\u306E\u30AF\u30EC\u30B8\u30C3\u30C8\u3068\u30E9\u30A4\u30BB\u30F3\u30B9')
    $inSection = $false
    $headerSeen = $false
    $dataRows = New-Object System.Collections.Generic.List[string]
    foreach ($line in (Get-Content -LiteralPath $readmePath -Encoding UTF8)) {
        if ($line -match '^#{1,6}\s+(.*?)\s*$') {
            $inSection = ($Matches[1] -eq $headingText)
            $headerSeen = $false
            continue
        }
        if (-not $inSection -or $line -notmatch '^\s*\|') { continue }
        if (-not $headerSeen) { $headerSeen = $true; continue }      # header row
        if ($line -match '^\s*\|[\s:|-]+\|?\s*$') { continue }       # separator row
        $dataRows.Add($line)
    }
    foreach ($row in $dataRows) {
        foreach ($m in [regex]::Matches($row, '\]\(([^)\s]+)')) {
            $target = $m.Groups[1].Value
            if ($target -match '^[A-Za-z][A-Za-z0-9+.-]*:' -or $target.StartsWith('/') -or $target.StartsWith('#')) { continue }
            $target = [System.Uri]::UnescapeDataString(($target -split '#')[0]).Replace('\', '/')
            $stack = New-Object System.Collections.Generic.List[string]
            $escaped = $false
            foreach ($seg in $target.Split('/')) {
                if ($seg -eq '' -or $seg -eq '.') { continue }
                if ($seg -eq '..') {
                    if ($stack.Count -eq 0) { $escaped = $true; break }
                    $stack.RemoveAt($stack.Count - 1)
                } else { $stack.Add($seg) }
            }
            if (-not $escaped) { $readmeLinks += , ($stack.ToArray()) }
        }
    }
} else {
    $problems.Add('missing file: README.md')
}
# True when a normalized link is the folder itself or inside it (compared per path segment).
function Test-LinkInFolder([string[]]$linkSegments, [string]$folderPath) {
    $folderSegments = $folderPath.Split('/')
    if ($linkSegments.Count -lt $folderSegments.Count) { return $false }
    for ($i = 0; $i -lt $folderSegments.Count; $i++) {
        if ($linkSegments[$i] -ne $folderSegments[$i]) { return $false }
    }
    return $true
}
foreach ($folder in $assetFolders) {
    $path = Join-Path $RepoRoot $folder
    $licenses = @()
    if (Test-Path -LiteralPath $path -PathType Container) {
        $licenses = @(Get-ChildItem -LiteralPath $path -File | Where-Object { $_.Name -like 'LICENSE*' })  # -like is case-insensitive
    }
    if ($licenses.Count -eq 0) { $problems.Add("(2) no LICENSE* file: $folder") }
    if (-not ($readmeLinks | Where-Object { Test-LinkInFolder $_ $folder })) {
        $problems.Add("(3) no row linking to the folder in README.md: $folder")
    }
    $isNonCommercial = $licenses | Where-Object {
        Select-String -LiteralPath $_.FullName -Pattern 'Attribution-NonCommercial|CC BY-NC' -Quiet
    }
    if ($isNonCommercial -and -not (Test-Path -LiteralPath (Join-Path $path 'NOTICE.md') -PathType Leaf)) {
        $problems.Add("(4) CC BY-NC folder without NOTICE.md: $folder")
    }
}

$problems | ForEach-Object { Write-Output "[CheckAssets] $_" }
if ($problems.Count -gt 0) { exit 1 }
Write-Output '[CheckAssets] all files, licenses, README rows and NOTICE files of 43_assets 3.1, 3.4 are ok'
exit 0
