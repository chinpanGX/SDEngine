# main にマージした要件の状態を「検証済み」にする。Finish-Group.ps1 が、マージのあとに呼ぶ。
# 実行: pwsh -NoProfile -File Tools/Docs/Complete-MergedPlans.ps1 -Id <要件 ID,要件 ID,...>
# 変えるのは「実装済み・未検証」の要件だけ。補足に、通っていないことか人の判断待ちを示す言葉がある要件は、
# 済んだかどうかを機械で決められないので変えずに「残した:」の行で出す。呼んだ人が中身を見て Set-PlanStatus.ps1 で決める。
param([Parameter(Mandatory)][string]$Id)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'DocsLib.ps1')

$heldRe = '保留|条件未達|直せなかった|レビューの指摘が残った'
$rows = @{}
foreach ($f in (Get-PlanGroupFiles (Join-Path (Get-WorkRoot) '実装計画'))) {
    foreach ($l in (Read-DocLines $f.FullName)) {
        if ($l -match '^\|[^|]*\|\s*(?<id>[^|]+?)\s*\|[^|]*\|\s*(?<note>[^|]*?)\s*\|\s*実装済み・未検証\s*\|\s*$') { $rows[$Matches.id] = $Matches.note }
    }
}
foreach ($one in ($Id -split '[,\s]+' | Where-Object { $_ } | Sort-Object -Unique)) {
    if (-not $rows.ContainsKey($one)) { continue }
    if ($rows[$one] -match $heldRe) { Write-Output "残した: $one（補足に「$($Matches[0])」がある）"; continue }
    & (Join-Path $PSScriptRoot 'Set-PlanStatus.ps1') -Id $one -Status '検証済み'
}
