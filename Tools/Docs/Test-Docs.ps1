# docs の機械的な検査。読み取りだけで、docs は変更しない。
# 実行: pwsh -NoProfile -File Tools/Docs/Test-Docs.ps1
# 検査: リンク切れ、index.md が最新か、仕様書の要件 ID の重複、仕様書と未確定事項の対応、仕様書の「状態」欄。
# 終了コード: エラーがあれば 1、なければ 0（警告だけなら 0）。出力は問題だけを短く出す。

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'DocsLib.ps1')

$root = Get-WorkRoot
$errors = [System.Collections.Generic.List[string]]::new()
$warnings = [System.Collections.Generic.List[string]]::new()
$files = @(Get-DocFile -Root $root) + @(Get-Item -LiteralPath (Join-Path $root 'index.md') -ErrorAction SilentlyContinue)

# 1. リンク切れ（コードの中のリンクは見ない）。1次情報/ も見る（リンク先だけは書き換えてよい。8 を参照）
foreach ($f in $files) {
    $rel = Get-RelPath $root $f.FullName
    $dir = Split-Path -Parent $f.FullName
    $inFence = $false
    $no = 0
    foreach ($line in (Read-DocLines $f.FullName)) {
        $no++
        if ($line -match '^\s*```') { $inFence = -not $inFence; continue }
        if ($inFence) { continue }
        $text = $line -replace '`[^`]*`', ''
        foreach ($m in [regex]::Matches($text, '\[[^\]]*\]\(([^)\s]+)(?:\s+"[^"]*")?\)')) {
            $target = $m.Groups[1].Value
            if ($target -match '^(https?:|mailto:|#)') { continue }
            $target = [uri]::UnescapeDataString(($target -replace '#.*$', ''))
            if ($target -eq '') { continue }
            if ($target.Contains('\')) { $errors.Add("リンクは / で書く（\ はビューアで壊れる）: ${rel}:$no → $target"); continue }
            $full = [System.IO.Path]::GetFullPath((Join-Path $dir $target))
            if (-not (Test-Path -LiteralPath $full)) { $errors.Add("リンク切れ: ${rel}:$no → $target") }
        }
    }
}

# 2. 生成物（index.md、要件一覧.md）が最新か
foreach ($g in @(@{ Name = 'index.md'; Content = (Build-DocsIndex -Root $root) }, @{ Name = '要件一覧.md'; Content = (Build-RequirementList -Root $root) })) {
    $p = Join-Path $root $g.Name
    $actual = if (Test-Path -LiteralPath $p) { [System.IO.File]::ReadAllText($p, $script:Utf8) -replace "`r`n", "`n" } else { '' }
    if ($actual -ne $g.Content) { $errors.Add("$($g.Name) が古い: pwsh -NoProfile -File Tools/Docs/Update-DocsIndex.ps1 を実行する") }
}

# 3. 仕様書: 「状態」欄、要件 ID の重複
$specDir = Join-Path $root '仕様書'
$idOwner = @{}
$nameOwner = @{}
if (Test-Path -LiteralPath $specDir) {
    foreach ($f in (Get-ChildItem -LiteralPath $specDir -Recurse -File -Filter *.md | Sort-Object FullName)) {
        $name = Get-RelPath $specDir $f.FullName
        $lines = Read-DocLines $f.FullName
        if (-not (Get-DocField $lines '状態')) { $warnings.Add("状態の欄が無い: 仕様書/$name") }
        foreach ($r in (Get-RequirementRow $lines)) {
            $id = $r.Id
            if ($idOwner.ContainsKey($id) -and $idOwner[$id] -ne $name) {
                $errors.Add("要件 ID の重複: $id（仕様書/$($idOwner[$id]) と 仕様書/$name）")
            } else { $idOwner[$id] = $name }
            if (-not $r.Name) { $warnings.Add("機能名が無い要件: $id（仕様書/$name）") }
            elseif ($nameOwner.ContainsKey($r.Name) -and $nameOwner[$r.Name] -ne $id) {
                $warnings.Add("機能名の重複: 「$($r.Name)」（$($nameOwner[$r.Name]) と $id）")
            } else { $nameOwner[$r.Name] = $id }
        }
    }
}

# 4. 未確定事項と仕様書の対応（同名の仕様書があり、そこからリンクされていること）
$pendDir = Join-Path $root '未確定事項'
if (Test-Path -LiteralPath $pendDir) {
    foreach ($f in (Get-ChildItem -LiteralPath $pendDir -Recurse -File -Filter *.md | Sort-Object FullName)) {
        $name = Get-RelPath $pendDir $f.FullName
        $spec = Join-Path $specDir ($name -replace '/', [System.IO.Path]::DirectorySeparatorChar)
        if (-not (Test-Path -LiteralPath $spec)) { $warnings.Add("対応する仕様書が無い: 未確定事項/$name"); continue }
        $body = [System.IO.File]::ReadAllText($spec, $script:Utf8)
        if (-not $body.Contains("未確定事項/$name")) { $warnings.Add("仕様書からリンクされていない: 未確定事項/$name") }
    }
}

# 5. ファイルの体裁（BOM、CRLF、未完成の印）
$allDocs = @($files)
foreach ($f in $allDocs) {
    $rel = Get-RelPath $root $f.FullName
    $bytes = [System.IO.File]::ReadAllBytes($f.FullName)
    if ($bytes.Length -ge 3 -and $bytes[0] -eq 0xEF -and $bytes[1] -eq 0xBB -and $bytes[2] -eq 0xBF) { $errors.Add("BOM が付いている（UTF-8 は BOM なし）: $rel") }
    if ($bytes -contains 13) { $warnings.Add("CRLF が含まれる（改行は LF）: $rel") }
}
foreach ($dirName in '仕様書', '未確定事項') {
    $d = Join-Path $root $dirName
    if (-not (Test-Path -LiteralPath $d)) { continue }
    foreach ($f in (Get-ChildItem -LiteralPath $d -Recurse -File -Filter *.md)) {
        $rel = Get-RelPath $root $f.FullName
        $no = 0
        foreach ($line in (Read-DocLines $f.FullName)) {
            $no++
            if ($line -match '\b(TODO|TBD|FIXME)\b|<<[A-Z0-9]+>>') { $errors.Add("未完成の印: ${rel}:$no → $($Matches[0])") }
        }
        $count = (Read-DocLines $f.FullName).Count
        if ($count -gt 400) { $warnings.Add("長すぎる（$count 行。400 行を超えたら分割を考える）: $rel") }
    }
}

# 6. 仕様書の冒頭の表、優先度、番号
$allowedStatus = '^(確定|一部未確定|任意|下書き)'
$numbers = @{}
# 作る順番は 実装計画/ だけに書く（D-PH-08、D-PH-11）。要件が実装計画のどれかのファイルに載っているかを調べる。
$planDir = Join-Path $root '実装計画'
$planText = $null
if (Test-Path -LiteralPath $planDir) {
    # まとまりのファイルは 未完了/ と 完了/ にある
    $planFiles = @(@(Get-ChildItem -LiteralPath $planDir -File -Filter *.md) + @(Get-PlanGroupFiles $planDir) | Sort-Object Name)
    $planText = ($planFiles | ForEach-Object { [System.IO.File]::ReadAllText($_.FullName) }) -join "`n"
    # まとまりのファイルは、README の一覧から辿れるようにする
    $readme = Join-Path $planDir 'README.md'
    $readmeText = if (Test-Path -LiteralPath $readme) { [System.IO.File]::ReadAllText($readme) } else { '' }
    foreach ($pf in $planFiles) {
        if ($pf.Name -eq 'README.md') { continue }
        $pr = Get-RelPath $planDir $pf.FullName
        if ($pf.Name -notmatch '^\d{2}_') { $warnings.Add("実装計画のファイル名が「番号_まとまり.md」でない: 実装計画/$pr") }
        if (-not $readmeText.Contains("]($pr)")) { $warnings.Add("実装計画/README.md の一覧に無い: 実装計画/$pr") }
    }
}
if ($null -eq $planText) { $warnings.Add('実装計画/ が無い（作る順番を書く場所）') }
if (Test-Path -LiteralPath $specDir) {
    foreach ($f in (Get-ChildItem -LiteralPath $specDir -Recurse -File -Filter *.md | Sort-Object FullName)) {
        $name = Get-RelPath $specDir $f.FullName
        $lines = Read-DocLines $f.FullName
        foreach ($field in '対象', '状態', '版', '作成日', '出典') {
            if (-not (Get-DocField $lines $field)) { $warnings.Add("冒頭の表に「$field」が無い: 仕様書/$name") }
        }
        $status = Get-DocField $lines '状態'
        if ($status -and ($status -notmatch $allowedStatus)) { $warnings.Add("状態が「確定 / 一部未確定 / 任意 / 下書き」で始まらない: 仕様書/$name") }
        $date = Get-DocField $lines '作成日'
        if ($date -and ($date -notmatch '^\d{4}-\d{2}-\d{2}$')) { $warnings.Add("作成日が YYYY-MM-DD でない: 仕様書/$name") }
        $isOptional = $name.StartsWith('任意/')
        foreach ($r in (Get-RequirementRow $lines)) {
            if ($isOptional -and $r.Priority -notmatch '^任意') { $errors.Add("任意フォルダの要件が「任意」でない: $($r.Id)（優先度: $($r.Priority)）") }
            if (-not $isOptional -and $r.Priority -notmatch '^必須') { $errors.Add("必須の要件が「必須」でない: $($r.Id)（優先度: $($r.Priority)、仕様書/$name）") }
            if ($null -ne $planText -and -not $planText.Contains("| $($r.Id) |")) { $warnings.Add("実装計画に無い要件: $($r.Id)（仕様書/$name）") }
        }
        if ($f.Name -match '^(\d{2})_') {
            $n = $Matches[1]
            if ($numbers.ContainsKey($n)) { $warnings.Add("ファイル番号の重複: $n（仕様書/$($numbers[$n]) と 仕様書/$name）") } else { $numbers[$n] = $name }
        }
    }
}

# 7. 宙に浮いた ID 参照（存在しない ID を引用していないか）。仕様書と未確定事項の本文が対象。
$defined = @{ FR = @{}; D = @{}; Q = @{}; R = @{}; S = @{}; P = @{} }
if (Test-Path -LiteralPath $specDir) {
    foreach ($f in (Get-ChildItem -LiteralPath $specDir -Recurse -File -Filter *.md)) {
        foreach ($r in (Get-RequirementRow (Read-DocLines $f.FullName))) { $defined.FR[$r.Id] = $true }
    }
}
$draft = Join-Path $root '1次情報/草案'
$p03 = Join-Path $draft '03_decisions.md'
# D- は、草案 03（2026-11-21 まで）と 決定記録.md（それ以降）で定義する。両方を通して ID は重複させない
$pDecisions = Join-Path $root '1次情報/決定記録.md'
$dOwner = @{}
foreach ($src in @(@{ Path = $p03; Name = '草案/03_decisions.md' }, @{ Path = $pDecisions; Name = '決定記録.md' })) {
    if (-not (Test-Path -LiteralPath $src.Path)) { continue }
    foreach ($l in (Read-DocLines $src.Path)) {
        if ($l -match '^\|\s*(D-[A-Z]+-\d+)\s*\|') {
            $id = $Matches[1]
            if ($dOwner.ContainsKey($id) -and $dOwner[$id] -ne $src.Name) { $errors.Add("D- の ID の重複: $id（1次情報/$($dOwner[$id]) と 1次情報/$($src.Name)）") }
            elseif (-not $dOwner.ContainsKey($id)) { $dOwner[$id] = $src.Name }
        }
    }
}
$p02 = Join-Path $draft '02_wireframes.md'
foreach ($id in $dOwner.Keys) { $defined.D[$id] = $true }
# Q- と R- は、草案のどのファイルの表でも定義される（04 のほか、05 の Q-ENV など）。草案は変更しないので、全ファイルを読む
if (Test-Path -LiteralPath $draft) { foreach ($df in (Get-ChildItem -LiteralPath $draft -File -Filter *.md)) { foreach ($l in (Read-DocLines $df.FullName)) {
    if ($l -match '^\|\s*(Q-[A-Z]+-\d+)\s*\|') { $defined.Q[$Matches[1]] = $true }
    if ($l -match '^\|\s*(R-\d+)\s*\|') { $defined.R[$Matches[1]] = $true } } } }
if (Test-Path -LiteralPath $p02) { foreach ($l in (Read-DocLines $p02)) { if ($l -match '^#+\s+(S-\d+)\b') { $defined.S[$Matches[1]] = $true } } }
if (Test-Path -LiteralPath $pendDir) {
    foreach ($f in (Get-ChildItem -LiteralPath $pendDir -Recurse -File -Filter *.md)) {
        foreach ($id in (Get-PendingId (Read-DocLines $f.FullName))) { $defined.P[$id] = $true }
    }
}
# 決まって未確定事項から消した項目の ID は、git の履歴（消した行）から集め、定義済みとして扱う。
# 仕様書は、決めた中身の出典として、消した ID を引く（履歴は git log で読む）。一度も無かった ID は、これまでどおり警告する。
$resolvedP = 0
try {
    # コミット済みの履歴と、まだコミットしていない変更の両方を見る
    $hist = @(& git -C $root log -p --format= -- '未確定事項' 2>$null) + @(& git -C $root diff HEAD -- '未確定事項' 2>$null)
    foreach ($l in $hist) {
        if ($l -match '^-(?:#{2,4}\s+|\|\s*(?:\*\*)?)([A-Z]{1,2}-\d+(?:-\d+)*(?:-[A-Z]+)?)(?:\*\*)?(?:\s|\|)') {
            if (-not $defined.P.ContainsKey($Matches[1])) { $defined.P[$Matches[1]] = $true; $resolvedP++ }
        }
    }
} catch { $warnings.Add('git の履歴を読めなかったので、決めて消した未確定の ID も警告に出る') }
$refRules = @(
    @{ Kind = 'FR'; Pattern = '\bFR-[A-Z]+-\d{2}(?:-[A-Z]+)?\b' },
    @{ Kind = 'FR'; Pattern = '\bNFR-\d{2}\b' },
    @{ Kind = 'D'; Pattern = '\bD-[A-Z]+-\d{2}\b' },
    @{ Kind = 'Q'; Pattern = '\bQ-[A-Z]+-\d{2}\b' },
    @{ Kind = 'R'; Pattern = '(?<![A-Za-z-])R-\d{2}\b' },
    @{ Kind = 'S'; Pattern = '(?<![A-Za-z-])S-\d{2}\b' },
    @{ Kind = 'P'; Pattern = '(?<![A-Za-z-])[A-Z]-\d{2}-\d{2}(?:-[A-Z]+)?\b' }
)
$dangling = @{}
foreach ($dirName in '仕様書', '未確定事項') {
    $d = Join-Path $root $dirName
    if (-not (Test-Path -LiteralPath $d)) { continue }
    foreach ($f in (Get-ChildItem -LiteralPath $d -Recurse -File -Filter *.md)) {
        $rel = Get-RelPath $root $f.FullName
        $no = 0
        foreach ($line in (Read-DocLines $f.FullName)) {
            $no++
            $text = $line -replace '\]\([^)]*\)', ']'
            foreach ($rule in $refRules) {
                foreach ($m in [regex]::Matches($text, $rule.Pattern)) {
                    $id = $m.Value
                    if ($defined[$rule.Kind].ContainsKey($id)) { continue }
                    if ($dangling.ContainsKey($id)) { $dangling[$id].Count++ } else { $dangling[$id] = [pscustomobject]@{ Where = "${rel}:$no"; Count = 1 } }
                }
            }
        }
    }
}
foreach ($id in ($dangling.Keys | Sort-Object)) {
    $w = $dangling[$id]
    $warnings.Add("定義が見つからない ID の引用: $id（$($w.Where)、計 $($w.Count) 回）")
}

# 8. 1次情報は追記だけ、草案は変更しない。どちらも、リンク先だけを直す書き換えは認める。まだコミットしていない変更（HEAD との差分）を見る
try {
    # 草案: 内容を変えない移動（R100）と、書き換え（M。中身は下で行ごとに見る）だけを認める。移動元も見えるように、docs 全体の差分から草案に関わる行を選ぶ
    foreach ($l in @(& git -C $root -c core.quotepath=false diff HEAD -M --name-status -- '.' 2>$null)) {
        if ($l -and $l.Contains('1次情報/草案/') -and $l -notmatch '^(R100|M)\t') { $errors.Add("1次情報/草案/ は変更しない: $($l -replace '\t', ' ')") }
    }
    foreach ($l in @(& git -C $root -c core.quotepath=false ls-files --others --exclude-standard -- '1次情報/草案' 2>$null)) {
        if ($l) { $errors.Add("1次情報/草案/ にファイルを足さない: $l") }
    }
    # 行ごと: 消した行は、リンク先だけを変えて足した行と対になること。草案は、対にならない足した行も認めない
    $diffs = [ordered]@{}
    $cur = ''
    foreach ($l in @(& git -C $root -c core.quotepath=false diff HEAD -M -- '1次情報' 2>$null)) {
        if ($l -match '^\+\+\+ (?:b/)?(.*)$') { $cur = $Matches[1]; $diffs[$cur] = @{ Del = @(); Add = [System.Collections.Generic.List[string]]::new() }; continue }
        if ($l -match '^--- ' -or -not $cur) { continue }
        if ($l -match '^-') { $diffs[$cur].Del += $l.Substring(1) }
        elseif ($l -match '^\+') { $diffs[$cur].Add.Add(($l.Substring(1) -replace '\]\([^)]*\)', ']()')) }
    }
    foreach ($k in $diffs.Keys) {
        $pool = $diffs[$k].Add
        foreach ($x in $diffs[$k].Del) {
            $i = $pool.IndexOf(($x -replace '\]\([^)]*\)', ']()'))
            if ($i -ge 0) { $pool.RemoveAt($i) } else { $errors.Add("1次情報 は追記だけ（行の削除・書き換え。リンク先だけの書き換えは認める）: $k → $($x.Trim())") }
        }
        if ($k.Contains('1次情報/草案/') -and $pool.Count) { $errors.Add("1次情報/草案/ は変更しない（リンク先だけの書き換えは認める）: $k → $($pool[0].Trim())") }
    }
} catch { $warnings.Add('git の差分を読めなかったので、1次情報 の変更を検査していない') }

function Write-Problem($Label, $List) {
    if ($List.Count -eq 0) { return }
    Write-Output "[$Label] $($List.Count) 件"
    $List | Select-Object -First 30 | ForEach-Object { Write-Output "  $_" }
    if ($List.Count -gt 30) { Write-Output "  …ほか $($List.Count - 30) 件" }
}

Write-Output "検査したファイル: $($files.Count)、エラー: $($errors.Count)、警告: $($warnings.Count)"
Write-Problem 'エラー' $errors
Write-Problem '警告' $warnings
if ($errors.Count -gt 0) { exit 1 }
exit 0
