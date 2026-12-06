# docs 用スクリプトの共通部品。単体では実行しない（ほかのスクリプトが読み込む）。
# 読み取りだけで、docs は変更しない。

[system.globalization.cultureinfo]::currentculture = [system.globalization.cultureinfo]::invariantculture
$script:Utf8 = [System.Text.UTF8Encoding]::new($false)
[Console]::OutputEncoding = $script:Utf8

# 作業用の文書の置き場所（main の作業ツリーの work/。入れ子の別リポジトリ）。どの worktree から呼んでも同じ 1 か所を返す。
function Get-WorkRoot {
    $common = (& git -C $PSScriptRoot rev-parse --path-format=absolute --git-common-dir).Trim()
    Join-Path (Split-Path -Parent $common) 'work'
}

# 実装計画のまとまりのファイル（NN_名前.md）と、要件ごとの作業の計画のフォルダ（NN_名前/）。
# 済んでいないまとまりは 実装計画/未完了/、全要件が検証済みか承認済みのまとまりは 実装計画/完了/ に置く。番号順に返す。
function Get-PlanGroupFiles {
    param([string]$PlanDir)
    Get-ChildItem -LiteralPath $PlanDir -Recurse -Depth 1 -File -Filter *.md |
        Where-Object { $_.Name -match '^\d{2}_' -and $_.Directory.Name -in '未完了', '完了' } | Sort-Object Name
}
function Get-PlanGroupDirs {
    param([string]$PlanDir)
    Get-ChildItem -LiteralPath $PlanDir -Recurse -Depth 1 -Directory |
        Where-Object { $_.Name -match '^\d{2}_' -and $_.Parent.Name -in '未完了', '完了' } | Sort-Object Name
}

function Get-DocFile {
    param([string]$Root)
    Get-ChildItem -LiteralPath $Root -Recurse -File -Filter *.md |
        Where-Object { $_.FullName -notmatch '[\\/]tools[\\/]' } |
        Sort-Object { $_.FullName }
}

function Get-RelPath {
    param([string]$Root, [string]$Path)
    [System.IO.Path]::GetRelativePath($Root, $Path) -replace '\\', '/'
}

function Read-DocLines {
    param([string]$Path)
    [System.IO.File]::ReadAllLines($Path, $script:Utf8)
}

function Get-DocTitle {
    param([string[]]$Lines)
    foreach ($l in $Lines) {
        if ($l -match '^# (.+)$') { return $Matches[1].Trim() }
    }
    '(見出しなし)'
}

# 冒頭の表の「| 名前 | 値 |」の行から値を取る
function Get-DocField {
    param([string[]]$Lines, [string]$Name)
    foreach ($l in ($Lines | Select-Object -First 30)) {
        if ($l -match ('^\|\s*' + [regex]::Escape($Name) + '\s*\|\s*(.+?)\s*\|\s*$')) { return $Matches[1] }
    }
    $null
}

# 表の 1 行を、セルの配列にする（`\|` はセルの区切りにしない）
function Split-TableRow {
    param([string]$Line)
    $t = $Line.Trim()
    if ($t.StartsWith('|')) { $t = $t.Substring(1) }
    if ($t.EndsWith('|') -and -not $t.EndsWith('\|')) { $t = $t.Substring(0, $t.Length - 1) }
    [regex]::Split($t, '(?<!\\)\|') | ForEach-Object { $_.Trim() }
}

# 要件の定義の行（5 列以上）を返す。{ Name, Id, Priority }
#   新しい表: | 機能名 | 要件 | 優先度 | 受け入れ条件 | 出典 | ID |（ID は最後の列）
#   古い表  : | ID | 要件 | 優先度 | 受け入れ条件 | 出典 |（Name は空）
#   作る順番（時期）は、仕様書に書かない。work/実装計画/ に書く（D-PH-08、D-PH-11）。
# ID とリンクだけの対応表（3 列）は、定義ではないので数えない。
function Get-RequirementRow {
    param([string[]]$Lines)
    $idPattern = '^(FR-[A-Z]+-\d+(?:-[A-Z]+)?|NFR-\d+)$'
    $mode = $null
    foreach ($l in $Lines) {
        if ($l -notmatch '^\s*\|') { $mode = $null; continue }
        $cells = @(Split-TableRow $l)
        if ($cells.Count -eq 0) { continue }
        if ($cells[0] -eq '機能名') { $mode = 'last'; continue }
        if ($cells[0] -eq 'ID') { $mode = 'first'; continue }
        if ($l -match '^[\s:\-|]+$') { continue }
        if ($cells.Count -lt 5) { continue }
        if ($mode -eq 'last') {
            $id = ($cells[-1] -replace '\*\*', '').Trim()
            if ($id -match $idPattern) { [pscustomobject]@{ Name = ($cells[0] -replace '\*\*', ''); Id = $id; Priority = $cells[2] } }
        } else {
            $id = ($cells[0] -replace '\*\*', '').Trim()
            if ($id -match $idPattern) { [pscustomobject]@{ Name = ''; Id = $id; Priority = $cells[2] } }
        }
    }
}

# 要件 ID（FR-xxx-nn、NFR-nn）の一覧
function Get-RequirementId {
    param([string[]]$Lines)
    @(Get-RequirementRow $Lines) | ForEach-Object { $_.Id } | Sort-Object -Unique
}

# 未確定項目の ID（N-21-01、X-01、P-42-01 など）。表の先頭の列、または見出し（### P-42-01 …）にあるもの。
function Get-PendingId {
    param([string[]]$Lines)
    $ids = foreach ($l in $Lines) {
        if ($l -match '^\|\s*(?:\*\*)?([A-Z]{1,2}-\d+(?:-\d+)*(?:-[A-Z]+)?)(?:\*\*)?\s*\|') { $Matches[1] }
        elseif ($l -match '^#{2,4}\s+([A-Z]{1,2}-\d+(?:-\d+)*(?:-[A-Z]+)?)(?:\s|$)') { $Matches[1] }
    }
    $ids | Sort-Object -Unique
}

# [文字](リンク) を 文字 だけにする（表のセルを短くするため）
function Remove-MdLink {
    param([string]$Text)
    if ($null -eq $Text) { return '' }
    [regex]::Replace($Text, '\[([^\]]*)\]\([^)]*\)', '$1')
}

# FR-HIE-01, FR-HIE-02, FR-HIE-06 → FR-HIE-01〜06
function Format-IdRange {
    param([string[]]$Ids)
    if (-not $Ids) { return '' }
    $items = foreach ($id in $Ids) {
        if ($id -match '^(.*-)(\d+)$') { [pscustomobject]@{ P = $Matches[1]; N = [int]$Matches[2]; W = $Matches[2].Length } }
    }
    $parts = foreach ($g in ($items | Group-Object P | Sort-Object Name)) {
        $nums = $g.Group | ForEach-Object { $_.N }
        $min = [int]($nums | Measure-Object -Minimum).Minimum
        $max = [int]($nums | Measure-Object -Maximum).Maximum
        $w = $g.Group[0].W
        if ($min -eq $max) { '{0}{1}' -f $g.Name, $min.ToString("D$w") }
        else { '{0}{1}〜{2}' -f $g.Name, $min.ToString("D$w"), $max.ToString("D$w") }
    }
    $parts -join '、'
}

function ConvertTo-TableCell {
    param([string]$Text)
    if ($null -eq $Text) { return '' }
    ($Text -replace '\|', '\|' -replace '\*\*', '').Trim()
}

function Limit-Text {
    param([string]$Text, [int]$Max)
    if ($null -eq $Text) { return '' }
    if ($Text.Length -le $Max) { return $Text }
    $Text.Substring(0, $Max) + '…'
}

# work/要件一覧.md の内容を作る（機能名 → ID → 仕様書）。時刻は入れない。
function Build-RequirementList {
    param([string]$Root)
    $specDir = Join-Path $Root '仕様書'
    $order = @('基盤', '描画', 'キャラクター', 'エディタ', '品質', '任意')
    $files = Get-ChildItem -LiteralPath $specDir -Recurse -File -Filter *.md | Sort-Object {
        $r = Get-RelPath $specDir $_.FullName
        $c = if ($r.Contains('/')) { $r.Substring(0, $r.IndexOf('/')) } else { '' }
        $i = [array]::IndexOf($order, $c)
        '{0:D2}|{1}' -f $(if ($i -lt 0) { 99 } else { $i }), $r
    }
    $sb = [System.Text.StringBuilder]::new()
    [void]$sb.Append("# 要件一覧`n`n")
    [void]$sb.Append("<!-- このファイルは Tools/Docs/Update-DocsIndex.ps1 が生成する。手で書き換えない。 -->`n`n")
    [void]$sb.Append("機能名から、ID と、書かれている仕様書を引く。ID は、文書の間の紐づけ用の記号。`n`n")
    [void]$sb.Append("作る順番は [実装計画](実装計画/README.md)。`n`n")
    [void]$sb.Append("| 分類 | 機能名 | ID | 仕様書 |`n|---|---|---|---|`n")
    $n = 0
    foreach ($f in $files) {
        $rel = Get-RelPath $Root $f.FullName
        $inner = Get-RelPath $specDir $f.FullName
        $category = if ($inner.Contains('/')) { $inner.Substring(0, $inner.IndexOf('/')) } else { '' }
        $base = [System.IO.Path]::GetFileNameWithoutExtension($f.Name)
        foreach ($r in (Get-RequirementRow (Read-DocLines $f.FullName))) {
            $name = if ($r.Name) { ConvertTo-TableCell $r.Name } else { '（機能名なし）' }
            [void]$sb.Append("| $category | $name | $($r.Id) | [$base]($rel) |`n")
            $n++
        }
    }
    [void]$sb.Append("`n合計: $n 件`n")
    $sb.ToString().TrimEnd("`n") + "`n"
}

# work/index.md の内容を作る。時刻は入れない（差分を意味のある変更だけにする）。
function Build-DocsIndex {
    param([string]$Root)

    $sections = @(
        @{ Dir = '仕様書';     Kind = 'spec';    Title = '仕様書（確定した要件。実装計画の根拠）' },
        @{ Dir = '未確定事項'; Kind = 'pending'; Title = '未確定事項（確定していない項目。実装せずに報告する）' },
        @{ Dir = '実装計画';   Kind = 'plain';   Title = '実装計画（作る順番。ファイル名の番号が順番。進み具合は Get-PlanStatus.ps1）' },
        @{ Dir = '1次情報';    Kind = 'plain';   Title = '1次情報（元の情報。決定記録は追記だけ。草案は提案書で、変更しない）' },
        @{ Dir = 'notes';      Kind = 'plain';   Title = 'notes（下書きと検討の記録。決定ではない）' },
        @{ Dir = 'rules';      Kind = 'plain';   Title = 'rules（作業のルール）' },
        @{ Dir = '';           Kind = 'plain';   Title = 'docs 直下' }
    )

    $all = Get-DocFile -Root $Root | Where-Object { $_.Name -ne 'index.md' }
    $sb = [System.Text.StringBuilder]::new()
    [void]$sb.Append("# 作業用の文書の索引`n`n")
    [void]$sb.Append("<!-- このファイルは Tools/Docs/Update-DocsIndex.ps1 が生成する。手で書き換えない。 -->`n`n")
    [void]$sb.Append("- 読み方: 必要な文書だけを開く。まず「仕様書」の該当ファイルを見る。`n")
    [void]$sb.Append("- 履歴: log.md は作らない。変更の履歴は ``git log``（``pwsh -NoProfile -File Tools/Docs/Get-DocsLog.ps1``）で見る。`n")
    [void]$sb.Append("- 機能名から探す: [要件一覧.md](要件一覧.md)（機能名 → ID → 仕様書。生成物）`n")
    [void]$sb.Append("- ルール: [wiki.md](../.claude/rules/wiki.md)、[documents.md](../.claude/rules/documents.md)（SDEngine の ``.claude/rules/``）`n`n")

    foreach ($s in $sections) {
        $files = $all | Where-Object {
            $rel = Get-RelPath $Root $_.FullName
            if ($s.Dir -eq '') { $rel -notmatch '/' } else { $rel.StartsWith($s.Dir + '/') }
        }
        # 要件ごとの作業の計画は載せない。まとまりのファイルの表から辿る（D-DOC-129）
        if ($s.Dir -eq '実装計画') { $files = $files | Where-Object { (Get-RelPath $Root $_.FullName) -notmatch '^実装計画/[^/]+/[^/]+/' } }
        if (-not $files) { continue }
        if ($s.Kind -in 'spec', 'pending') {
            $order = @('基盤', '描画', 'キャラクター', 'エディタ', '品質', '任意')
            $files = $files | Sort-Object {
                $r = Get-RelPath $Root $_.FullName
                $inner = $r.Substring($s.Dir.Length + 1)
                $c = if ($inner.Contains('/')) { $inner.Substring(0, $inner.IndexOf('/')) } else { '' }
                $i = [array]::IndexOf($order, $c)
                '{0:D2}|{1}' -f $(if ($i -lt 0) { 99 } else { $i }), $r
            }
        }
        [void]$sb.Append("## $($s.Title)`n`n")
        switch ($s.Kind) {
            'spec'    { [void]$sb.Append("| 分類 | ファイル | 状態 | 要件 ID | 行数 |`n|---|---|---|---|---|`n") }
            'pending' { [void]$sb.Append("| 分類 | ファイル | 項目数 | 行数 |`n|---|---|---|---|`n") }
            default   { [void]$sb.Append("| ファイル | 行数 |`n|---|---|`n") }
        }
        foreach ($f in $files) {
            $rel = Get-RelPath $Root $f.FullName
            $lines = Read-DocLines $f.FullName
            $title = ConvertTo-TableCell (Get-DocTitle $lines)
            $link = "[$title]($rel)"
            $inner = $rel.Substring($s.Dir.Length + 1)
            $category = if ($inner.Contains('/')) { $inner.Substring(0, $inner.IndexOf('/')) } else { '' }
            switch ($s.Kind) {
                'spec' {
                    $status = ConvertTo-TableCell (Limit-Text (Remove-MdLink (Get-DocField $lines '状態')) 30)
                    $ids = Format-IdRange @(Get-RequirementId $lines)
                    [void]$sb.Append("| $category | $link | $status | $ids | $($lines.Count) |`n")
                }
                'pending' {
                    $n = @(Get-PendingId $lines).Count
                    [void]$sb.Append("| $category | $link | $n | $($lines.Count) |`n")
                }
                default { [void]$sb.Append("| $link | $($lines.Count) |`n") }
            }
        }
        [void]$sb.Append("`n")
    }
    $sb.ToString().TrimEnd("`n") + "`n"
}
