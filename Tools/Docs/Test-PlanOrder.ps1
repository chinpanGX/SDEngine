# 実装計画の作る順番の整合性を調べる。読み取りだけで、docs は変更しない。
# 実行: pwsh -NoProfile -File Tools/Docs/Test-PlanOrder.ps1
# 調べること（D-PH-14: どの要件も、それより前の要件だけで作れて確かめられる順に並べる）:
#   - 作業の計画の「先に要るもの」に書いた要件 ID が、表でその要件より前にあるか。
#   - まとまりの表の要件と、作業の計画のファイル（<番号>_<名前>/<ID>.md）が 1 対 1 か。
#     状態が「検証済み」か「承認済み」の要件は、作業の計画を消してよい（D-DOC-129）。
# 00（全体を通して守るもの）と 99（人の確認）は順番を持たないので、前後の判定に使わない。
# 1 つでも見つかれば、終了コード 1。
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'DocsLib.ps1')

$root = Get-WorkRoot
$planDir = Join-Path $root '実装計画'
$rowRe = '^\|\s*[^|]*?\s*\|\s*(?<id>(?:FR|NFR)-[A-Z0-9-]+?)\s*\|'
$idRe = '\b(?:FR-[A-Z]+-\d+(?:-[A-Z]+)?|NFR-\d+)\b'

# 表の順番（まとまりの番号と行）
$order = @{}
$groupOf = @{}
$done = @{}
$position = 0
foreach ($f in (Get-ChildItem -LiteralPath $planDir -File -Filter *.md | Where-Object { $_.Name -match '^\d{2}_' } | Sort-Object Name)) {
    $num = $f.Name.Substring(0, 2)
    foreach ($l in (Read-DocLines $f.FullName)) {
        if ($l -notmatch $rowRe) { continue }
        $id = $Matches.id
        $groupOf[$id] = $f.BaseName
        if ($l -match '\|\s*(検証済み|承認済み)\s*\|\s*$') { $done[$id] = $true }
        if ($num -notin '00', '99') { $order[$id] = $position++ }
    }
}

$problems = [System.Collections.Generic.List[string]]::new()

# 表と作業の計画のファイルが 1 対 1 か
$planFiles = @{}
foreach ($dir in (Get-ChildItem -LiteralPath $planDir -Directory | Where-Object { $_.Name -match '^\d{2}_' })) {
    foreach ($f in (Get-ChildItem -LiteralPath $dir.FullName -File -Filter *.md)) {
        $id = $f.BaseName
        $planFiles[$id] = $f
        if (-not $groupOf.ContainsKey($id)) { $problems.Add("表に無い作業の計画: $($dir.Name)/$($f.Name)") }
        elseif ($groupOf[$id] -ne $dir.Name) { $problems.Add("作業の計画のフォルダが表と違う: $($dir.Name)/$($f.Name)（表は $($groupOf[$id])）") }
    }
}
foreach ($id in $groupOf.Keys) {
    if (-not $planFiles.ContainsKey($id) -and -not $done.ContainsKey($id)) { $problems.Add("作業の計画のファイルが無い: $id（$($groupOf[$id])）") }
}

# 「先に要るもの」の要件が前にあるか
foreach ($id in ($planFiles.Keys | Sort-Object)) {
    if (-not $order.ContainsKey($id)) { continue }
    $lines = Read-DocLines $planFiles[$id].FullName
    # 互いに依存する組（D-PH-16）として書いた要件は、後ろにあってよい（隣り合わせて一緒に確かめる）
    $pairs = @{}
    foreach ($l in $lines) {
        if ($l -notmatch 'D-PH-16') { continue }
        foreach ($m in [regex]::Matches($l, $idRe)) { $pairs[$m.Value] = $true }
    }
    $inSection = $false
    foreach ($l in $lines) {
        if ($l -match '^#{1,6}\s') { $inSection = $l -match '^###\s*先に要るもの'; continue }
        if (-not $inSection) { continue }
        # 前提ではないと断った行（「このあと」「後ろの要件」「表で後ろ」、前で最小の形を作る D-PH-17）は数えない
        if ($l -match 'このあと|後ろの|表で後ろ|すぐ後ろ|D-PH-17') { continue }
        foreach ($m in [regex]::Matches($l, $idRe)) {
            $dep = $m.Value
            if ($dep -eq $id) { continue }
            if (-not $groupOf.ContainsKey($dep)) { $problems.Add("$id の先に要るものに、表に無い要件: $dep"); continue }
            if (-not $order.ContainsKey($dep)) { continue }
            if ($order[$dep] -gt $order[$id] -and -not $pairs.ContainsKey($dep)) {
                $problems.Add("$id（$($groupOf[$id])）の先に要るもの $dep が後ろにある（$($groupOf[$dep])）: $($l.Trim())")
            }
        }
    }
}

if ($problems.Count -eq 0) {
    Write-Output "作る順番の問題: 0 件（作業の計画 $($planFiles.Count) 件）"
    exit 0
}
$problems | Sort-Object -Unique | ForEach-Object { Write-Output $_ }
Write-Output "作る順番の問題: $($problems.Count) 件"
exit 1
