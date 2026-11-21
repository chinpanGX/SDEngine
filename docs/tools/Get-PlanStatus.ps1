# 実装計画（docs/実装計画/）の進み具合と、次に作る要件を出す。読み取りだけで、docs は変更しない。
# 実行: pwsh -NoProfile -File docs/tools/Get-PlanStatus.ps1 [-All]
#   既定: まとまりごとの状態の件数と、次に作る要件（番号順で最初の「未着手」、保留を除く）を出す。
#   -All: 「未着手」以外の要件と、保留の要件も一覧にする。
# 00（全体を通して守るもの）と 99（人の確認）は、次に作る要件の対象にしない。
param([switch]$All)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'DocsLib.ps1')

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$planDir = Join-Path $root '実装計画'
if (-not (Test-Path -LiteralPath $planDir)) { Write-Output '実装計画のフォルダが無い: docs/実装計画/'; exit 1 }

$states = @('未着手', '実装済み・未検証', '検証済み', '承認済み')
$rowRe = '^\|\s*(?<name>[^|]*?)\s*\|\s*(?<id>[^|]+?)\s*\|[^|]*\|\s*(?<note>[^|]*?)\s*\|\s*(?<state>' + ($states -join '|') + ')\s*\|\s*$'

$next = $null
$listed = [System.Collections.Generic.List[string]]::new()
$total = @{}; foreach ($s in $states) { $total[$s] = 0 }

Write-Output ('{0,-4} {1,-36} {2}' -f '番号', 'まとまり', ($states -join ' / '))
foreach ($f in (Get-ChildItem -LiteralPath $planDir -File -Filter *.md | Where-Object { $_.Name -match '^\d{2}_' } | Sort-Object Name)) {
    $num = $f.Name.Substring(0, 2)
    $count = @{}; foreach ($s in $states) { $count[$s] = 0 }
    foreach ($l in (Read-DocLines $f.FullName)) {
        if ($l -notmatch $rowRe) { continue }
        $state = $Matches.state; $id = $Matches.id; $name = $Matches.name; $note = $Matches.note
        $count[$state]++; $total[$state]++
        $held = $note -match '保留'
        if ($All -and ($state -ne '未着手' -or $held)) { $listed.Add("  $num $id ${name}: $state$(if ($held) { "（$note）" })") }
        if (-not $next -and $state -eq '未着手' -and -not $held -and $num -notin '00', '99') {
            $next = "$id $name（実装計画/$($f.Name)）"
        }
    }
    $title = [System.IO.Path]::GetFileNameWithoutExtension($f.Name).Substring(3)
    Write-Output ('{0,-4} {1,-36} {2}' -f $num, $title, (($states | ForEach-Object { $count[$_] }) -join ' / '))
}
Write-Output ('合計: ' + (($states | ForEach-Object { "$_ $($total[$_])" }) -join '、'))
if ($All -and $listed.Count -gt 0) { Write-Output '未着手以外と保留:'; $listed | ForEach-Object { Write-Output $_ } }
Write-Output ('次に作る要件: ' + $(if ($next) { $next } else { 'なし（すべて着手済みか保留）' }))
