# デモのプロジェクト（Samples/Demo/Assets/ の下の C++）のスクリプトを、Library/ScriptAssemblies/ にビルドする。
# Runtime.exe は、起動のときにこの DLL を読む。DLL が無いか古いと、スクリプトの型（Time Of Day など）が動かない。
# Library/ScriptAssemblies/ は Debug と Release で 1 つなので、テストの前に、動かす構成でビルドし直す。
# ビルドは、同じ構成の Editor.Cli.exe の script build に任せる（エディタと同じ ScriptBuilder）。
# 終了コード: 0 = 成功、1 = ビルドエラー、2 = Editor.Cli.exe が無い。
# 実行: pwsh -NoProfile -File Tools/Build-Scripts.ps1 [-WorkTree <worktree>] [-Configuration Debug|Release]
param(
    [string]$WorkTree = (Split-Path -Parent $PSScriptRoot),
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug'
)
$ErrorActionPreference = 'Stop'
$WorkTree = (Resolve-Path -LiteralPath $WorkTree).Path
$cli = Join-Path $WorkTree "Build\bin\$Configuration\Editor.Cli.exe"
if (-not (Test-Path -LiteralPath $cli)) {
    Write-Output "Script build: Editor.Cli.exe not found: $cli (build it first)"
    exit 2
}
$output = (& $cli script build --project (Join-Path $WorkTree 'Samples\Demo') 2>&1 | ForEach-Object { "$_" }) -join "`n"
$result = $null
if ($LASTEXITCODE -eq 0) {
    try { $result = $output | ConvertFrom-Json } catch { $result = $null }
}
if ($null -eq $result -or -not $result.ok) {
    Write-Output "Script build FAIL ($Configuration): $output"
    exit 1
}
Write-Output "Script build OK ($Configuration): $(@($result.dlls | ForEach-Object { Split-Path $_ -Leaf }) -join ', ')"
