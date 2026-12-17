# 文書を STE（Simplified Technical English）の考え方で書き直す前と後で、内容が変わっていないことを確かめる。
# 読み取りだけで、文書は変更しない。
#
# ファイルごとに前と後を比べ、次のどれかが違えば NG にする。
#   front matter、見出しの行、コードブロック（フェンスの行を含む全体）、インラインコードの集まり、
#   リンク先（`](...)` の中）、英数字の語の集まり（インラインコードを除いた本文から。決定の ID を含む）、
#   表の行ごとの `|` の数、後のファイルが無いか空、日本語の字数（ひらがな、カタカナ、漢字）の比が 0.85〜1.30 の外。
# 字数の比の範囲の外は、内容を削ったか足した疑いとして扱う。
# 箇条書きの数と、数字の語の出てくる回数の差は、知らせるだけにする。
# 1 つの項目を 2 つに分けることと、文を分けて同じ数をもう一度書くことがあるため。
#
# 例: pwsh -NoProfile -File Tools/Docs/Test-SteInvariants.ps1 -Before <バックアップのフォルダ> -After <worktree>
#     pwsh -NoProfile -File Tools/Docs/Test-SteInvariants.ps1 -Before <バックアップのフォルダ> -After <worktree> -Path "docs/index.md,README.md"
# 終了コード: NG があれば 1、なければ 0。
param(
    # 書き直す前のファイルを、リポジトリと同じ相対パスで置いたフォルダ（バックアップ）
    [string]$Before,
    # 書き直したあとのフォルダ（リポジトリか worktree の最上位）
    [string]$After,
    # 比べるファイル（-Before からの相対パス）。省略すると、-Before の下の .md を全部比べる
    [string[]]$Path,
    [switch]$SelfTest
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'DocsLib.ps1')

$JapaneseChar = '[ぁ-ゖァ-ヺー々一-鿿]'
$AlnumWord = '[A-Za-z0-9][A-Za-z0-9_.+#/\-]*[A-Za-z0-9+#]|[A-Za-z0-9]'

# 1 ファイルの本文から、比べる部分を取り出す
function Get-SteParts {
    param([string]$Text)
    $lines = $Text -split '\r?\n'
    $front = @()
    $start = 0
    if ($lines.Count -gt 0 -and $lines[0] -eq '---') {
        for ($i = 1; $i -lt $lines.Count; $i++) { if ($lines[$i] -eq '---') { $front = $lines[0..$i]; $start = $i + 1; break } }
    }
    $blocks = [System.Collections.Generic.List[string]]::new()
    $prose = [System.Collections.Generic.List[string]]::new()
    $fence = $null
    $block = $null
    for ($i = $start; $i -lt $lines.Count; $i++) {
        $l = $lines[$i]
        if ($l -match '^\s*(`{3,}|~{3,})') {
            $mark = $Matches[1][0]
            if (-not $fence) { $fence = $mark; $block = [System.Collections.Generic.List[string]]::new(); $block.Add($l); continue }
            if ($mark -eq $fence) { $block.Add($l); $blocks.Add($block -join "`n"); $fence = $null; continue }
        }
        if ($fence) { $block.Add($l) } else { $prose.Add($l) }
    }
    # 閉じていないコードブロックも、最後までを 1 つのブロックとして比べる
    if ($fence) { $blocks.Add($block -join "`n") }

    $proseText = $prose -join "`n"
    $noCode = $proseText -replace '(`+)(.+?)\1', ' '
    $words = @([regex]::Matches($noCode, $AlnumWord) | ForEach-Object Value)
    $numbers = @{}
    foreach ($w in $words) { if ($w -match '^\d+$') { $numbers[$w] = 1 + [int]$numbers[$w] } }
    @{
        'front matter'     = @($front)
        '見出し'           = @($prose | Where-Object { $_ -match '^\s{0,3}#{1,6}\s' } | ForEach-Object { $_.TrimEnd() })
        'コードブロック'   = @($blocks)
        'リンク先'         = @([regex]::Matches($proseText, '\]\(([^)]+)\)') | ForEach-Object { $_.Groups[1].Value })
        '表の行'           = @($prose | Where-Object { $_.TrimStart().StartsWith('|') })
        'インラインコード' = [System.Collections.Generic.HashSet[string]]::new([string[]]@([regex]::Matches($proseText, '(`+)(.+?)\1') | ForEach-Object Value), [StringComparer]::Ordinal)
        '英数字の語'       = [System.Collections.Generic.HashSet[string]]::new([string[]]$words, [StringComparer]::Ordinal)
        '数字の回数'       = $numbers
        '箇条書きの数'     = @($prose | Where-Object { $_ -match '^\s*([-*+]|\d+\.)\s' }).Count
        '日本語の字数'     = [regex]::Matches($proseText, $JapaneseChar).Count
    }
}

# 前と後の本文を比べ、{ Problems, Notes, Ratio } を返す
function Compare-SteText {
    param([string]$BeforeText, [string]$AfterText)
    $b = Get-SteParts $BeforeText
    $a = Get-SteParts $AfterText
    $problems = [System.Collections.Generic.List[string]]::new()
    $notes = [System.Collections.Generic.List[string]]::new()

    foreach ($key in 'front matter', '見出し', 'コードブロック', 'リンク先', '表の行') {
        $bl = @($b[$key])
        $al = @($a[$key])
        $bv = if ($key -eq '表の行') { @($bl | ForEach-Object { ($_ -split '\|').Count - 1 }) } else { $bl }
        $av = if ($key -eq '表の行') { @($al | ForEach-Object { ($_ -split '\|').Count - 1 }) } else { $al }
        if ($bv.Count -eq $av.Count -and (($bv -join "`n") -ceq ($av -join "`n"))) { continue }
        $n = [Math]::Min($bv.Count, $av.Count)
        $i = 0
        while ($i -lt $n -and "$($bv[$i])" -ceq "$($av[$i])") { $i++ }
        $bs = if ($i -lt $bl.Count) { $bl[$i] } else { '(無し)' }
        $as = if ($i -lt $al.Count) { $al[$i] } else { '(無し)' }
        $label = if ($key -eq '表の行') { '表の行ごとの | の数' } else { $key }
        $problems.Add(("{0}が違う: 前 {1} 件、後 {2} 件。{3} 件目から違う: 前 '{4}'、後 '{5}'" -f $label, $bl.Count, $al.Count, ($i + 1), $bs, $as))
    }
    foreach ($key in 'インラインコード', '英数字の語') {
        $gone = @($b[$key] | Where-Object { -not $a[$key].Contains($_) } | Sort-Object)
        $new = @($a[$key] | Where-Object { -not $b[$key].Contains($_) } | Sort-Object)
        if ($gone.Count -or $new.Count) {
            $problems.Add(("{0}が違う: 消えた [{1}]。増えた [{2}]" -f $key, (($gone | Select-Object -First 15) -join ', '), (($new | Select-Object -First 15) -join ', ')))
        }
    }
    $ratio = $a['日本語の字数'] / [Math]::Max($b['日本語の字数'], 1)
    if ($ratio -lt 0.85 -or $ratio -gt 1.30) {
        $problems.Add(("日本語の字数の比が {0:0.00}（0.85〜1.30 の外）。内容を削ったか、足した疑い" -f $ratio))
    }

    if ($b['箇条書きの数'] -ne $a['箇条書きの数']) {
        $notes.Add(("箇条書きの数 {0} -> {1}" -f $b['箇条書きの数'], $a['箇条書きの数']))
    }
    $diff = foreach ($k in @(@($b['数字の回数'].Keys) + @($a['数字の回数'].Keys) | Sort-Object -Unique)) {
        $bc = [int]$b['数字の回数'][$k]
        $ac = [int]$a['数字の回数'][$k]
        if ($bc -ne $ac) { "$k ($bc -> $ac)" }
    }
    if ($diff) { $notes.Add("数字の語の回数が違う（元の文に無い数を足していないかを読む）: $($diff -join ', ')") }

    [pscustomobject]@{ Problems = $problems; Notes = $notes; Ratio = $ratio }
}

if ($SelfTest) {
    $base = @(
        '---', 'paths:', '  - "work/**"', '---', '',
        '# 見出し', '',
        '本文の文である。`Get-Item` を使い、ファイルを読む（Q-41）。',
        '長い文を分けて書くと、読み手が一回で分かる。理由は、文が短いほど誤読が減るためである。', '',
        '- 一つ目の項目と、その説明の文。',
        '- 二つ目の項目。[リンク](docs/index.md) を開く。', '',
        '| 列 | 説明 |', '|---|---|', '| a | セルの中の文。 |', '',
        '```powershell', 'Get-Item foo', '```'
    ) -join "`n"
    $cases = @(
        @('文を分けただけ', $base.Replace('`Get-Item` を使い、', '`Get-Item` を使う。'), ''),
        @('箇条書きを分けただけ', $base.Replace('- 一つ目の項目と、その説明の文。', "- 一つ目の項目。`n- その説明の文。"), ''),
        @('front matter', $base.Replace('"work/**"', '"docs/**"'), 'front matter'),
        @('見出し', $base.Replace('# 見出し', '# 見出しを変えた'), '見出し'),
        @('コードブロック', $base.Replace('Get-Item foo', 'Get-Item bar'), 'コードブロック'),
        @('インラインコード', $base.Replace('`Get-Item` を使い', 'それを使い'), 'インラインコード'),
        @('リンク先', $base.Replace('(docs/index.md)', '(docs/README.md)'), 'リンク先'),
        @('英数字の語', $base.Replace('本文の文である。', '本文の 2 つの文である。'), '英数字の語'),
        @('表の列', $base.Replace('| a | セルの中の文。 |', '| a | セルの中の文。 | 足した列 |'), '表の行ごとの'),
        @('字数の比', $base.Replace('長い文を分けて書くと、読み手が一回で分かる。理由は、文が短いほど誤読が減るためである。', '短い。'), '日本語の字数の比')
    )
    $bad = 0
    foreach ($c in $cases) {
        $r = Compare-SteText $base $c[1]
        $ok = if ($c[2] -eq '') { $r.Problems.Count -eq 0 } else { @($r.Problems | Where-Object { $_.StartsWith($c[2]) }).Count -eq 1 }
        if (-not $ok) { $bad++; Write-Output ("FAIL: {0}: {1}" -f $c[0], ($r.Problems -join ' / ')) }
    }
    if ((Compare-SteText $base $cases[1][1]).Notes.Count -ne 1) { $bad++; Write-Output 'FAIL: 箇条書きの数の差を知らせていない' }
    if ($bad -gt 0) { exit 1 }
    Write-Output 'OK: 自己検査'
    exit 0
}

if (-not $Before -or -not $After) { throw '-Before と -After を渡す（または -SelfTest）。' }
$Before = (Resolve-Path -LiteralPath $Before).Path
$After = (Resolve-Path -LiteralPath $After).Path
# pwsh -File は配列を渡せないので、カンマ区切りの 1 つの文字列も受ける
$names = if ($Path) {
    @($Path -split ',' | ForEach-Object { $_.Trim(" '`"") } | Where-Object { $_ })
} else {
    @(Get-ChildItem -LiteralPath $Before -Recurse -File -Force -Filter *.md | ForEach-Object { Get-RelPath $Before $_.FullName } | Sort-Object)
}
if ($names.Count -eq 0) { throw "比べるファイルが無い: $Before" }

$ng = 0
foreach ($name in $names) {
    $bp = Join-Path $Before $name
    $ap = Join-Path $After $name
    if (-not (Test-Path -LiteralPath $bp)) { throw "前のファイルが無い: $bp" }
    if (-not (Test-Path -LiteralPath $ap) -or (Get-Item -LiteralPath $ap).Length -eq 0) {
        $ng++
        Write-Output "NG $name"
        Write-Output '  - 後のファイルが無いか、空'
        continue
    }
    $r = Compare-SteText ([System.IO.File]::ReadAllText($bp, $script:Utf8)) ([System.IO.File]::ReadAllText($ap, $script:Utf8))
    if ($r.Problems.Count) { $ng++ }
    Write-Output ("{0} {1}（字数の比 {2:0.00}）" -f $(if ($r.Problems.Count) { 'NG' } else { 'OK' }), $name, $r.Ratio)
    foreach ($p in $r.Problems) { Write-Output "  - $p" }
    foreach ($n in $r.Notes) { Write-Output "  [注意] $n" }
}
Write-Output "比べたファイル: $($names.Count)、NG: $ng"
if ($ng -gt 0) { exit 1 }
exit 0
