# work/index.md と work/要件一覧.md を生成する。どちらも生成物なので、手で書き換えない。
# 実行: pwsh -NoProfile -File Tools/Docs/Update-DocsIndex.ps1 [-Check]
# -Check: 書き換えず、最新でなければ終了コード 1 を返す。
# -WorkRoot: work の代わりに調べるフォルダ（検査用。省くと main の work/）

param([switch]$Check, [string]$WorkRoot)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'DocsLib.ps1')

$root = if ($WorkRoot) { $WorkRoot } else { Get-WorkRoot }
# 要件一覧.md を先に書く（index.md が、その行数を載せるため）
$stale = 0
foreach ($name in '要件一覧.md', 'index.md') {
    $content = if ($name -eq 'index.md') { Build-DocsIndex -Root $root } else { Build-RequirementList -Root $root }
    $t = @{ Name = $name; Content = $content }
    if ([string]::IsNullOrWhiteSpace($t.Content)) { throw "$($t.Name) の内容が空" }
    $path = Join-Path $root $t.Name
    $old = if (Test-Path -LiteralPath $path) { [System.IO.File]::ReadAllText($path, $script:Utf8) -replace "`r`n", "`n" } else { '' }
    if ($old -eq $t.Content) { Write-Output "$($t.Name): 変更なし"; continue }
    if ($Check) { Write-Output "$($t.Name): 古い"; $stale++; continue }
    [System.IO.File]::WriteAllText($path, $t.Content, $script:Utf8)
    Write-Output "$($t.Name): 更新した"
}
if ($Check -and $stale -gt 0) {
    Write-Output 'pwsh -NoProfile -File Tools/Docs/Update-DocsIndex.ps1 を実行する'
    exit 1
}
exit 0
