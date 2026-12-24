# デモの資材が Samples/Demo/Assets/ だけにあることを確かめる（RunTests.bat の L1 から回す）。
#   pwsh -NoProfile -File Tests/Check-DemoProject.ps1 [-Root <リポジトリの根>] [-Before <移す前のコミット>]
# -Before を渡すと、そのコミットの Assets/ と今の Samples/Demo/Assets/ で、.meta の GUID の集合が同じかも調べる。
# 見るのは Git に入ったファイルだけ。生成物の .meta は数えない。
# 終了コード: 0 = 合格、1 = 違反がある、2 = git の失敗か、GUID が前か後で 0 個
param(
    [string]$Root = (Split-Path -Parent $PSScriptRoot),
    [string]$Before = ''
)

$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new()
$violation = $false
$broken = $false

function Get-Guids([string[]]$target) {
    $lines = @(& git -C $Root grep -hoiE '^guid: [0-9a-f]{32}' @target)
    # git grep は、一致が無いだけでも 1 を返す。
    if ($LASTEXITCODE -gt 1 -or $lines.Count -eq 0) {
        Write-Host "[ERROR] no GUID was read: git grep $($target -join ' ') (exit code $LASTEXITCODE)"
        $script:broken = $true
    }
    return @($lines | ForEach-Object { $_.ToLowerInvariant() } | Sort-Object)
}

$tracked = @(& git -C $Root -c core.quotepath=off ls-files -- Assets)
if ($LASTEXITCODE -ne 0) {
    Write-Host "[ERROR] git ls-files failed (exit code $LASTEXITCODE)"
    $broken = $true
}
foreach ($path in $tracked) {
    Write-Host "[ERROR] tracked under Assets/: $path"
    $violation = $true
}

$summary = ''
if ($Before) {
    $old = @(Get-Guids @($Before, '--', 'Assets/*.meta'))
    $new = @(Get-Guids @('--', 'Samples/Demo/Assets/*.meta'))
    if ($old.Count -gt 0 -and $new.Count -gt 0) {
        foreach ($difference in @(Compare-Object $old $new)) {
            $where = if ($difference.SideIndicator -eq '<=') { 'only before the move' } else { 'only after the move' }
            Write-Host "[ERROR] $($difference.InputObject) ($where)"
            $violation = $true
        }
    }
    $summary = ", $($new.Count) GUIDs unchanged"
}

if ($violation) { exit 1 }
if ($broken) { exit 2 }
Write-Host "[OK] demo project: no file under Assets/$summary"
exit 0
