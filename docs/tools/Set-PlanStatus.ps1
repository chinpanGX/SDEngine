# 実装計画（docs/実装計画/）の、1 つの要件の状態の欄を書き換え、補足に 1 文を足す。まとまりのファイルを読まずに済ませるため。
# 実行: pwsh -NoProfile -File docs/tools/Set-PlanStatus.ps1 -Id <要件 ID> -Status <状態> [-Note <補足に足す文>] [-Root <リポジトリのフォルダ>]
#   -Status: 未着手 / 実装済み・未検証 / 検証済み / 承認済み（README の「状態の欄」）
#   -Note: 補足の欄の終わりに足す（今の補足とリンクは残す）。表が崩れないよう「|」は「｜」にする
#   -Root: 書き換えるリポジトリ（既定はこのスクリプトのリポジトリ）。worktree の実装計画を書き換えるときに、そのフォルダを渡す
# 書き換えた行の要件 ID と、前と後の状態だけを出す。要件が 1 行に決まらなければ、何も書かずにエラーで終わる。
param(
    [Parameter(Mandatory = $true)][string]$Id,
    [Parameter(Mandatory = $true)][ValidateSet('未着手', '実装済み・未検証', '検証済み', '承認済み')][string]$Status,
    [string]$Note = '',
    [string]$Root = ''
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'DocsLib.ps1')

if (-not $Root) { $Root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path }
$planDir = Join-Path $Root 'docs\実装計画'
if (-not (Test-Path -LiteralPath $planDir)) { throw "実装計画のフォルダが無い: $planDir" }

$states = @('未着手', '実装済み・未検証', '検証済み', '承認済み')
$rowRe = '^(?<head>\|\s*[^|]*?\s*\|\s*' + [regex]::Escape($Id) + '\s*\|[^|]*\|)\s*(?<note>[^|]*?)\s*\|\s*(?<state>' + ($states -join '|') + ')\s*\|\s*$'

$hits = @()
foreach ($f in (Get-ChildItem -LiteralPath $planDir -File -Filter *.md | Where-Object { $_.Name -match '^\d{2}_' })) {
    $lines = Read-DocLines $f.FullName
    for ($i = 0; $i -lt $lines.Count; $i++) {
        if ($lines[$i] -match $rowRe) { $hits += [pscustomobject]@{ File = $f; Index = $i } }
    }
}
if ($hits.Count -ne 1) { throw "要件 $Id の行が $($hits.Count) 個ある（1 個のはず）。" }

$file = $hits[0].File.FullName
$text = [System.IO.File]::ReadAllText($file, $script:Utf8)
if (-not $text) { throw "読めなかった: $file" }
$lines = $text -split "`n"
$line = $lines[$hits[0].Index]
$null = $line -match $rowRe
$old = $Matches.state
$newNote = $Matches.note
if ($Note) {
    $add = ($Note -replace '\|', '｜' -replace '\r?\n', ' ').Trim()
    $newNote = if ($newNote) { "$newNote $add" } else { $add }
}
$lines[$hits[0].Index] = "$($Matches.head) $newNote | $Status |"
$out = $lines -join "`n"
if (-not $out) { throw '書き込む中身が空。' }
[System.IO.File]::WriteAllText($file, $out, $script:Utf8)

Write-Output "$Id`: $old → $Status（$(Get-RelPath $Root $file)）"
