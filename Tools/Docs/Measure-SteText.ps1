# 文書を STE（Simplified Technical English）の考え方で書き直す前と後に、文の形を数える。
# 読み取りだけで、文書は変更しない。
#
# 数える文: front matter、コードブロック、見出し、HTML コメントの行、空行、表の区切りの行を除き、残りの行を「。」で分けたもの。
# 表の行は、セルごとに分ける。インラインコードは 1 字に数え、リンクは表示の文字だけにする。
# 8 字未満の文と、ひらがなを含まない文は数えない。行をまたぐ文は、行ごとに別の文として数える。
# 字数は半角の空白を数えない。英数字の語の前後の空白で、日本語の文が長く見えないようにするため。
# 「字数」の列だけは、ファイル全体（コードブロックと空白を含む）の字数にする。サブエージェントに渡す量の見積もりに使うため。
#
# 例: pwsh -NoProfile -File Tools/Docs/Measure-SteText.ps1 -Path "docs,README.md,Tools/*/README.md"
#     pwsh -NoProfile -File Tools/Docs/Measure-SteText.ps1 -Path work/仕様書 -List Long -Top 20
param(
    # 調べるファイルかフォルダ（-Root からの相対パス。ワイルドカードを使える）。フォルダは、中の .md を全部調べる
    [string[]]$Path = @('.'),
    # 既定は、このスクリプトがあるリポジトリの最上位
    [string]$Root,
    # 集計の単位にするフォルダの深さ
    [int]$Depth = 2,
    # フォルダごとではなく、ファイルごとに 1 行を出す
    [switch]$Files,
    # 当てはまる文を「ファイル:行」で出す。Long は長い順
    [ValidateSet('Long', 'Paren', 'DoubleNeg', 'Vague')][string]$List,
    [int]$Top = 50,
    # これを超える字数の文を、長い文として数える
    [int]$MaxLength = 60,
    [switch]$SelfTest
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'DocsLib.ps1')

# 書き直しの対象にしないファイル（-Root からの相対パス）。
# 1次情報は追記だけ、index.md と要件一覧.md は生成物、LICENSE と NOTICE は原文のまま残すもの、
# MarkdownViewer の fixtures と vendor は、テストの入力と外から持ってきたファイルのため。
$Excluded = @(
    '^work/1次情報/', '^work/index\.md$', '^work/要件一覧\.md$',
    '^Samples/Demo/Assets/(.*/)?(LICENSE|NOTICE)\.md$',
    '^Tools/MarkdownViewer/tests/fixtures/', '^Tools/MarkdownViewer/assets/vendor/',
    '(^|/)\.obsidian/', '(^|/)node_modules/', '(^|/)\.git/'
)
# 「〜しなければならない」も二重否定として数える。肯定の文（「〜する」）に直せるため。
$DoubleNeg = 'ないわけでは|なくはな|ないとは限ら|ずにはいられ|ないことはな|ない限り[^。]*ない|なければ[^。]*ない'
$Vague = 'かなり|ほぼ|少し|すぐ|いくつか|かもしれ'
# 括弧の中が ID、英数字、記号、読点、「〜」「§」だけなら、補足の文として数えない。決定の ID だけの括弧（範囲を「〜」で書いたものを含む）は、括弧のままでよいため。
$IdOnly = '^[\x20-\x7E、〜§]+$'

function Get-SteLength {
    param([string]$Text)
    ($Text -replace '[ \t]', '').Length
}

# 1 ファイルの行から、文を { Line, Text } で返す
function Get-SteSentence {
    param([string[]]$Lines)
    $start = 0
    if ($Lines.Count -gt 0 -and $Lines[0] -eq '---') {
        for ($i = 1; $i -lt $Lines.Count; $i++) { if ($Lines[$i] -eq '---') { $start = $i + 1; break } }
    }
    $fence = $null
    for ($i = $start; $i -lt $Lines.Count; $i++) {
        $l = $Lines[$i]
        if ($l -match '^\s*(`{3,}|~{3,})') {
            $mark = $Matches[1][0]
            if (-not $fence) { $fence = $mark } elseif ($mark -eq $fence) { $fence = $null }
            continue
        }
        if ($fence) { continue }
        if ($l -match '^\s*$|^\s{0,3}#{1,6}\s|^\s*<!--|^\s*\|?\s*:?-{3,}') { continue }
        $t = $l -replace '(`+)(.+?)\1', 'C'
        $t = $t -replace '!?\[([^\]]*)\]\([^)]*\)', '$1' -replace '\*\*', '' -replace '<br\s*/?>', ' '
        $t = $t -replace '^\s*(>\s*)+', '' -replace '^\s*([-*+]|\d+\.)\s+', '' -replace '^\[[ xX]\]\s*', ''
        $cells = if ($t -match '^\s*\|') { Split-TableRow $t } else { @($t) }
        foreach ($c in $cells) {
            foreach ($s in [regex]::Split($c, '(?<=。)')) {
                $s = $s.Trim()
                if ((Get-SteLength $s) -ge 8 -and $s -match '[ぁ-ゖ]') { [pscustomobject]@{ Line = $i + 1; Text = $s } }
            }
        }
    }
}

function Measure-SteSentence {
    param([string]$Text)
    $paren = $false
    foreach ($m in [regex]::Matches($Text, '[（(]([^（()）]+)[）)]')) {
        $inner = $m.Groups[1].Value
        if ((Get-SteLength $inner) -ge 15 -and $inner -notmatch $IdOnly) { $paren = $true }
    }
    [pscustomobject]@{
        Length    = Get-SteLength $Text
        Paren     = $paren
        DoubleNeg = $Text -match $DoubleNeg
        Vague     = @([regex]::Matches($Text, $Vague) | ForEach-Object Value)
    }
}

if ($SelfTest) {
    $sample = @(
        '---', 'paths: ["x"]', '---',
        '# 見出しの文は数えない。',
        '```', 'コードブロックの中の文は数えない。', '```',
        '短い文。',
        'これは `Get-Item -Path foo` を使って、ファイルを読むための文である。',
        '| 列 | 説明 |', '|---|---|', '| a | セルの中の文はセルごとに数える。もう一つの文もある。 |',
        '理由がある（この括弧の補足は十五字を超えるので長い括弧になる）。決定の ID は括弧のままでよい（Q-41、Q-42〜44）。',
        '書かなければならないので、ほぼ確実にすぐ終わる文である。'
    )
    $got = @(Get-SteSentence $sample)
    $m = @($got | ForEach-Object { Measure-SteSentence $_.Text })
    $checks = @(
        @('文の数', $got.Count, 6),
        @('長い括弧', @($m | Where-Object Paren).Count, 1),
        @('二重否定', @($m | Where-Object DoubleNeg).Count, 1),
        @('あいまい語', [int]($m | ForEach-Object { $_.Vague.Count } | Measure-Object -Sum).Sum, 2),
        @('インラインコードを 1 字に数える', $got[0].Text, 'これは C を使って、ファイルを読むための文である。')
    )
    $bad = @($checks | Where-Object { $_[1] -ne $_[2] })
    foreach ($b in $bad) { Write-Output ("FAIL: {0}: {1}（期待 {2}）" -f $b[0], $b[1], $b[2]) }
    if ($bad.Count -gt 0) { exit 1 }
    Write-Output 'OK: 自己検査'
    exit 0
}

if (-not $Root) { $Root = (& git -C $PSScriptRoot rev-parse --show-toplevel).Trim() }
$Root = (Resolve-Path -LiteralPath $Root).Path

# pwsh -File は配列を渡せないので、カンマ区切りの 1 つの文字列も受ける
$found = foreach ($p in ($Path -split ',' | ForEach-Object { $_.Trim(" '`"") } | Where-Object { $_ })) {
    $items = @(Get-Item -Path (Join-Path $Root $p) -ErrorAction SilentlyContinue)
    if ($items.Count -eq 0) { Write-Warning "見つからない: $p"; continue }
    foreach ($it in $items) {
        if ($it.PSIsContainer) { Get-ChildItem -LiteralPath $it.FullName -Recurse -File -Filter *.md } else { $it }
    }
}
$targets = @($found | Sort-Object FullName -Unique | Where-Object {
        $rel = Get-RelPath $Root $_.FullName
        -not ($Excluded | Where-Object { $rel -match $_ })
    })

$groups = [ordered]@{}
$hits = [System.Collections.Generic.List[object]]::new()
$vagueCount = @{}
$longHeader = "${MaxLength}字超"
foreach ($f in $targets) {
    $rel = Get-RelPath $Root $f.FullName
    $text = [System.IO.File]::ReadAllText($f.FullName, [System.Text.UTF8Encoding]::new($false))
    $segs = $rel.Split('/')
    $key = if ($Files -or $segs.Count -eq 1) { $rel } else { $segs[0..([Math]::Min($Depth, $segs.Count - 1) - 1)] -join '/' }
    if (-not $groups.Contains($key)) {
        $groups[$key] = [ordered]@{ 場所 = $key; ファイル = 0; 字数 = 0; 文 = 0; $longHeader = 0; 長い括弧 = 0; 二重否定 = 0; あいまい語 = 0 }
    }
    $g = $groups[$key]
    $g.ファイル++
    $g.字数 += $text.Length
    foreach ($s in Get-SteSentence ($text -split '\r?\n')) {
        $m = Measure-SteSentence $s.Text
        $g.文++
        if ($m.Length -gt $MaxLength) { $g[$longHeader]++ }
        if ($m.Paren) { $g.長い括弧++ }
        if ($m.DoubleNeg) { $g.二重否定++ }
        if ($m.Vague.Count -gt 0) { $g.あいまい語++ }
        foreach ($v in $m.Vague) { $vagueCount[$v] = 1 + [int]$vagueCount[$v] }
        $match = switch ($List) {
            'Long' { $m.Length -gt $MaxLength }
            'Paren' { $m.Paren }
            'DoubleNeg' { $m.DoubleNeg }
            'Vague' { $m.Vague.Count -gt 0 }
            default { $false }
        }
        if ($match) { $hits.Add([pscustomobject]@{ Where = "${rel}:$($s.Line)"; Length = $m.Length; Text = $s.Text }) }
    }
}

if ($List) {
    $shown = if ($List -eq 'Long') { $hits | Sort-Object Length -Descending } else { $hits }
    $shown | Select-Object -First $Top | ForEach-Object { "{0}`t{1}`t{2}" -f $_.Where, $_.Length, $_.Text }
    Write-Output "当てはまる文: $($hits.Count)（表示は最大 $Top）"
    exit 0
}

$rows = @($groups.Values | ForEach-Object { [pscustomobject]$_ })
$total = [ordered]@{ 場所 = '合計' }
foreach ($col in 'ファイル', '字数', '文', $longHeader, '長い括弧', '二重否定', 'あいまい語') {
    $total[$col] = [int]($rows | Measure-Object -Property $col -Sum).Sum
}
($rows + [pscustomobject]$total) | Format-Table -AutoSize | Out-String -Width 220 | Write-Output
$detail = ($vagueCount.GetEnumerator() | Sort-Object Value -Descending | ForEach-Object { "$($_.Key) $($_.Value)" }) -join '、'
Write-Output "あいまい語の内訳: $(if ($detail) { $detail } else { 'なし' })"
Write-Output ("サブエージェントの見込み（1 組 10〜20 万字）: {0}〜{1}" -f [Math]::Ceiling($total.字数 / 200000), [Math]::Ceiling($total.字数 / 100000))
