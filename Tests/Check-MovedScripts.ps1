# スクリプト（Assets/ の下）へ移した型のファイルが、Runtime/ に残っていないことを確かめる。
# 残っていると、エンジンの DLL とスクリプトの DLL の両方が同じ型を登録する。
# 型を移したら、$MOVED_PREFIXES にファイル名の始まりを足す。
# 実行: pwsh -NoProfile -File Tests/Check-MovedScripts.ps1 [-Root <リポジトリの根>]
param(
    [string]$Root = (Split-Path -Parent $PSScriptRoot)
)
$ErrorActionPreference = 'Stop'
$MOVED_PREFIXES = @('TimeOfDay', 'ClipKeyInput', 'OrbitCamera')

$runtime = Join-Path $Root 'Runtime'
if (-not (Test-Path -LiteralPath $runtime)) {
    Write-Output "[FAIL] moved scripts: Runtime folder not found: $runtime"
    exit 1
}
$found = @(Get-ChildItem -LiteralPath $runtime -Recurse -File | Where-Object {
        $name = $_.Name
        @($MOVED_PREFIXES | Where-Object { $name.StartsWith($_, [StringComparison]::OrdinalIgnoreCase) }).Count -gt 0
    })
if ($found.Count -gt 0) {
    foreach ($file in $found) {
        Write-Output "[FAIL] moved scripts: $([IO.Path]::GetRelativePath($Root, $file.FullName).Replace('\', '/'))"
    }
    exit 1
}
Write-Output "[OK] moved scripts: no file under Runtime/ starts with $($MOVED_PREFIXES -join ', ')"
