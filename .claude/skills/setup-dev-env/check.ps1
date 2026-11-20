# SDEngine 開発環境の確認。読み取りだけで、環境は変更しない。
# 実行: pwsh -NoProfile -File check.ps1
# 終了コード: 必須項目に MISSING があれば 1、なければ 0。

$ErrorActionPreference = 'Continue'
$results = [System.Collections.Generic.List[object]]::new()

function Add-Result($Name, $Status, $Detail, $Required = $true) {
    $results.Add([pscustomobject]@{ 項目 = $Name; 状態 = $Status; 詳細 = $Detail; 必須 = $Required })
}

# OS
$build = [Environment]::OSVersion.Version.Build
if ($build -ge 22000) { Add-Result 'Windows 11' 'OK' "build $build" }
else { Add-Result 'Windows 11' 'MISSING' "build $build（22000 以上が必要）" }

# GPU（DXR 1.1 の対応は、D3D12 の初期化（FR-RHI-01）のログで確かめる）
$gpus = Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue
if ($gpus) {
    $gpuText = ($gpus | ForEach-Object { "$($_.Name) (driver $($_.DriverVersion))" }) -join '; '
    Add-Result 'GPU' 'INFO' "$gpuText。DXR 1.1 は D3D12 の初期化（FR-RHI-01）で確認" $false
} else { Add-Result 'GPU' 'CHECK' 'GPU を取得できない' }

# MSVC Build Tools（vswhere で探す）
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vsPath = $null
if (Test-Path $vswhere) {
    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null
}
if ($vsPath) {
    $ver = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property catalog_productDisplayVersion 2>$null
    Add-Result 'MSVC（C++ ツール）' 'OK' "$vsPath ($ver)"
    $msbuild = Join-Path $vsPath 'MSBuild\Current\Bin\MSBuild.exe'
    if (Test-Path $msbuild) { Add-Result 'MSBuild' 'OK' $msbuild }
    else { Add-Result 'MSBuild' 'MISSING' "$msbuild が無い" }
} else {
    Add-Result 'MSVC（C++ ツール）' 'MISSING' 'C++ のワークロードが見つからない（install.ps1 -Item msvc）'
    Add-Result 'MSBuild' 'MISSING' 'MSVC と同時に入る'
}

# Visual Studio の「.NET デスクトップ開発」ワークロード（WPF の Editor を Visual Studio で開く・ビルドするのに要る）
if (Test-Path $vswhere) {
    $managed = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Workload.ManagedDesktop -property installationPath 2>$null
    if ($managed) { Add-Result 'VS .NET デスクトップ開発' 'OK' $managed }
    else { Add-Result 'VS .NET デスクトップ開発' 'MISSING' 'ワークロードが無い。VS で Editor（WPF）を開けず、msbuild で C# をビルドできない（install.ps1 -Item vs-dotnet）' }
}

# Windows SDK
$sdkRoot = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\Include'
$sdks = @()
if (Test-Path $sdkRoot) {
    $sdks = Get-ChildItem $sdkRoot -Directory | Where-Object Name -match '^10\.' |
        ForEach-Object { [version]$_.Name } | Sort-Object -Descending
}
if ($sdks.Count -gt 0 -and $sdks[0] -ge [version]'10.0.26100.0') { Add-Result 'Windows SDK' 'OK' "$($sdks[0])" }
elseif ($sdks.Count -gt 0) { Add-Result 'Windows SDK' 'MISSING' "$($sdks[0])（10.0.26100 以上が必要）" }
else { Add-Result 'Windows SDK' 'MISSING' '見つからない（MSVC のワークロードに含まれる）' }

# .NET SDK
$dotnet = Get-Command dotnet -ErrorAction SilentlyContinue
if ($dotnet) {
    $sdkList = & dotnet --list-sdks 2>$null
    $has10 = $sdkList | Where-Object { $_ -match '^10\.' }
    if ($has10) { Add-Result '.NET 10 SDK' 'OK' (($has10 | Select-Object -First 1) -replace '\s*\[.*$', '') }
    else { Add-Result '.NET 10 SDK' 'MISSING' '10.x が無い' }
} else { Add-Result '.NET 10 SDK' 'MISSING' 'dotnet が無い' }

# git
$git = Get-Command git -ErrorAction SilentlyContinue
if ($git) { Add-Result 'git' 'OK' ((& git --version) -join ' ') } else { Add-Result 'git' 'MISSING' 'git が無い' }

# Rider（2026.1 以上。product-info.json の version を読む）
$riderDirs = @(
    (Join-Path $env:LOCALAPPDATA 'Programs\Rider'),
    (Join-Path $env:LOCALAPPDATA 'Programs\JetBrains Rider*'),
    'C:\Program Files\JetBrains\*Rider*'
)
$riderVersions = foreach ($pattern in $riderDirs) {
    Get-Item $pattern -ErrorAction SilentlyContinue | Where-Object PSIsContainer | ForEach-Object {
        $pi = Join-Path $_.FullName 'product-info.json'
        if (Test-Path $pi) {
            try {
                $json = Get-Content $pi -Raw | ConvertFrom-Json
                $v = [version](($json.version -split '\.')[0..1] -join '.')
                [pscustomobject]@{ Version = $json.version; Major = $v; Path = $_.FullName }
            } catch { }
        }
    }
}
$bestRider = $riderVersions | Sort-Object Major -Descending | Select-Object -First 1
# IDE は Visual Studio（D-ENV-02）。Rider は使わないので、必須にしない。
if ($bestRider) { Add-Result 'Rider（使わない）' 'INFO' "$($bestRider.Version) ($($bestRider.Path))" $false }
else { Add-Result 'Rider（使わない）' 'INFO' '入っていない（不要）' $false }

# Graphics Tools（D3D12 Debug Layer）
if (Test-Path (Join-Path $env:SystemRoot 'System32\d3d12sdklayers.dll')) { Add-Result 'Graphics Tools（Debug Layer）' 'OK' 'd3d12sdklayers.dll がある' }
else { Add-Result 'Graphics Tools（Debug Layer）' 'MISSING' 'd3d12sdklayers.dll が無い（install.ps1 -Item graphics-tools）' }

# ルールのジャンクション（.claude/rules -> docs/rules）。無いと Claude Code にルールが読まれない
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
$rulesLink = Get-Item (Join-Path $repoRoot '.claude\rules') -Force -ErrorAction SilentlyContinue
$rulesReal = Join-Path $repoRoot 'docs\rules'
if ($rulesLink -and $rulesLink.LinkType -eq 'Junction' -and (Test-Path $rulesReal) -and
    (@($rulesLink.Target)[0] -replace '[\\/]+$', '') -ieq $rulesReal) {
    Add-Result 'ルールのリンク（.claude/rules）' 'OK' "docs/rules へのジャンクション"
} elseif ($rulesLink) {
    Add-Result 'ルールのリンク（.claude/rules）' 'MISSING' "あるが docs/rules へのジャンクションではない（LinkType=$($rulesLink.LinkType)）。消して install.ps1 -Item rules-link"
} else {
    Add-Result 'ルールのリンク（.claude/rules）' 'MISSING' '無い。ルールが Claude Code に読まれない（install.ps1 -Item rules-link）'
}

# PIX（任意）
$pix = Get-ChildItem 'C:\Program Files\Microsoft PIX' -Directory -ErrorAction SilentlyContinue | Select-Object -First 1
if ($pix) { Add-Result 'PIX（任意）' 'OK' $pix.FullName $false }
else { Add-Result 'PIX（任意）' 'CHECK' '未導入。実装を始める前に入れる（install.ps1 -Item pix）' $false }

# 管理者権限（install.ps1 の判断用）
$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
Add-Result '管理者権限のシェル' 'INFO' $(if ($isAdmin) { 'はい' } else { 'いいえ（msvc と graphics-tools は管理者で実行が要る）' }) $false

$results | Select-Object 項目, 状態, 詳細 | Format-Table -AutoSize -Wrap | Out-String -Width 200 | Write-Output

$missing = $results | Where-Object { $_.必須 -and $_.状態 -eq 'MISSING' }
if ($missing) {
    Write-Output "不足: $($missing.Count) 件（必須）"
    exit 1
}
Write-Output '必須項目はそろっている'
exit 0
