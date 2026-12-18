# まとまりの「未着手」の要件について、作業の計画のレビューが済んだかを出す。読み取りだけで、docs は変更しない。
# 実行: pwsh -NoProfile -File Tools/Docs/Get-PlanReview.ps1 -Group <番号>
# 済んだかは、作業の計画の冒頭の表の「計画のレビュー」の行で決める。値が「済み」で始まれば済み。
# 出力（1 要件 1 行）:
#   済み <ID>
#   要レビュー <ID> <作業の計画の work からの相対パス>
#   計画なし <ID>          作業の計画のファイルが無い（骨組みを書く前）
#   保留 <ID>              補足に「保留:」がある
# 最後の行: PLAN_REVIEW done=<数> todo=<数> missing=<数>
# 終了コード: 0。まとまりが見つからなければ 2。
param(
    [Parameter(Mandatory = $true)][string]$Group
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'DocsLib.ps1')

$work = Get-WorkRoot
$planDir = Join-Path $work '実装計画'
$groupFile = Get-PlanGroupFiles $planDir | Where-Object { $_.Name -like "$Group`_*" } | Select-Object -First 1
if (-not $groupFile) {
    Write-Output "まとまり $Group が無い"
    exit 2
}
$groupDir = Join-Path $groupFile.DirectoryName ([System.IO.Path]::GetFileNameWithoutExtension($groupFile.Name))

$idPattern = '^(FR-[A-Z]+-\d+(?:-[A-Z]+)?|NFR-\d+)$'
$done = 0; $todo = 0; $missing = 0
foreach ($line in (Read-DocLines $groupFile.FullName)) {
    if ($line -notmatch '^\s*\|') { continue }
    $cells = @(Split-TableRow $line)
    # まとまりの表は | 機能名 | ID | 補足 | 状態 | の形。状態が「未着手」の行だけを見る
    if ($cells.Count -lt 4 -or $cells[1] -notmatch $idPattern -or $cells[-1] -ne '未着手') { continue }
    $id = $cells[1]
    # 保留の要件は作らないので、レビューもしない（同じ要件でループを何度も回さないため）
    if ($cells[2] -match '保留[:：]') { Write-Output "保留 $id"; continue }
    $plan = Join-Path $groupDir "$id.md"
    if (-not (Test-Path -LiteralPath $plan)) {
        Write-Output "計画なし $id"
        $missing++
        continue
    }
    $value = Get-DocField (Read-DocLines $plan) '計画のレビュー'
    if ($value -and $value.StartsWith('済み')) {
        Write-Output "済み $id"
        $done++
    } else {
        Write-Output "要レビュー $id $(Get-RelPath $work $plan)"
        $todo++
    }
}
Write-Output "PLAN_REVIEW done=$done todo=$todo missing=$missing"
