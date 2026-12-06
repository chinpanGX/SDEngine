# 未着手の要件の作業の計画で、同じファイル（フルパス）を変えるものを出す（D-PH-56）。
# 見るのは作業の計画の「作るファイルとクラス」の表の「ファイル」の列だけ。本文の言及は数えない。
# 略記を展開する: `X.h/.cpp`、`X.xaml(.cs)`、ディレクトリだけのセル（`Dir/`）のあとの名前、`同上`。
# 名前は、リポジトリのファイル（git ls-files）と、ほかの作業の計画に出るより長いパスで、フルパスに直す。
# 決まらない名前（同じ名前のファイルが 2 つ以上）は「あいまい」と書き、フルパスでは数えない。
# 印: 登録＝登録の行を足すだけのファイル（作業の単位をまとめない。D-PH-56）、meta＝.meta、またぎ＝まとまりをまたぐ。
param(
    [string]$Root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path,
    [string]$Group,             # 例: 09。そのまとまりの要件が入る重なりだけを出す
    [string]$Id,                # 例: FR-PP-06。その要件が入る重なりだけを出す
    [switch]$AllStates,         # 未着手のほか、実装済み・未検証、検証済み、承認済みの要件も数える
    [switch]$IncludeRegistration, # 登録のファイルも出す（既定では件数だけ）
    [string]$Markdown           # 指定すると、結果を Markdown の表でこのファイルに書く
)
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
. (Join-Path $PSScriptRoot 'DocsLib.ps1')
$planDir = Join-Path (Get-WorkRoot) '実装計画'

# 登録の行を足すだけのファイル（D-PH-56）
$registrationRe = '(^|/)(main\.cpp|DeferredRenderer\.cpp|CommandLine\.(h|cpp)|RunTests\.bat|Run-Tests\.ps1|manifest\.json|[^/]+\.vcxproj(\.filters)?|[^/]+\.csproj|[^/]+\.slnx?)$'
$extRe = '\.(h|hpp|cpp|c|inl|hlsl|hlsli|cs|xaml|csproj|vcxproj|props|targets|json|scene|yaml|yml|png|ps1|bat|txt|mat|asset|meta|vrm|glb|gltf|exr|hdr|dds|ktx2|natvis|filters|sln|slnx|rc|def|config|xml|cube|prefab|anim|controller|volume)$'

# 1. 要件の状態（まとまりのファイルの表: | 機能名 | ID | 仕様書 | 補足 | 状態 |）
$req = @{}; $n = 0
foreach ($f in (Get-ChildItem -LiteralPath $planDir -File -Filter '*.md' | Where-Object { $_.Name -match '^\d{2}_' } | Sort-Object Name)) {
    foreach ($line in [IO.File]::ReadAllLines($f.FullName)) {
        if ($line -notmatch '^\|') { continue }
        $c = $line.Trim().Trim('|').Split('|') | ForEach-Object { $_.Trim() }
        if ($c.Count -lt 5 -or $c[1] -notmatch '^(FR|NFR)-[A-Z0-9-]+$' -or $req.ContainsKey($c[1])) { continue }
        $req[$c[1]] = [pscustomobject]@{ Id = $c[1]; Group = $f.Name.Substring(0, 2); Dir = $f.BaseName; State = $c[$c.Count - 1]; Held = ($c[3] -match '保留'); Order = $n++ }
    }
}


# 2. リポジトリのファイル（名前から引く）
$repoByName = @{}
foreach ($p in (git -C $Root ls-files)) {
    if ($p -match '^docs/') { continue }
    $b = ($p -split '/')[-1].ToLowerInvariant()
    if (-not $repoByName.ContainsKey($b)) { $repoByName[$b] = [Collections.Generic.List[string]]::new() }
    $repoByName[$b].Add($p)
}

function Expand-Span([string]$s, [ref]$prefix) {
    $s = $s.Trim(); $out = @()
    if ($s -match '^[^\s]+/$') { $prefix.Value = $s; return $out }
    $m = [regex]::Match($s, '^(?<a>[^\s()]+)\((?<b>\.[A-Za-z0-9]+)\)$')   # X.xaml(.cs)
    if ($m.Success) { return @($m.Groups['a'].Value, ($m.Groups['a'].Value + $m.Groups['b'].Value)) }
    if ($s -match '[\s()<>=;*]' -or $s -match '^\.') { return $out }        # コマンド、コード、ワイルドカード、拡張子だけ
    if ($s -eq 'main.cpp') { $s = 'Runtime/Runtime/main.cpp' }
    $m = [regex]::Match($s, '^(?<stem>.+?)\.(?<e1>[A-Za-z0-9]+)(?<rest>(/\.[A-Za-z0-9]+)+)$')  # X.h/.cpp
    $names = if ($m.Success) {
        @("$($m.Groups['stem'].Value).$($m.Groups['e1'].Value)") + @($m.Groups['rest'].Value -split '/' | Where-Object { $_ } | ForEach-Object { "$($m.Groups['stem'].Value)$_" })
    } else { @($s) }
    foreach ($x in $names) {
        if ($x -notmatch $extRe) { continue }
        if ($x -notmatch '/' -and $prefix.Value) { $x = $prefix.Value + $x }
        # ライブラリの名前から始まるパスは、リポジトリのフォルダから書く
        $libs = 'Asset|Core|EditorLink|RenderGraph|RenderHardwareInterface|RenderPipeline|Runtime|Scene|Shaders'
        if ($x -match "^($libs)/" -and $x -notmatch "^Runtime/($libs)/") { $x = 'Runtime/' + $x }
        elseif ($x -match '^(Editor|Editor\.Core)/' -and $x -notmatch '^Editor/(Editor|Editor\.Core)/') { $x = 'Editor/' + $x }
        $out += $x
    }
    return $out
}

# 3. 作業の計画の「作るファイルとクラス」の表
$rows = [Collections.Generic.List[object]]::new()
foreach ($r in $req.Values) {
    $planFile = Join-Path $planDir (Join-Path $r.Dir "$($r.Id).md")
    if (-not (Test-Path -LiteralPath $planFile)) { continue }
    $lines = [IO.File]::ReadAllLines($planFile)
    $inMake = $false; $col = -1; $last = ''
    for ($i = 0; $i -lt $lines.Count; $i++) {
        $l = $lines[$i]
        if ($l -match '^#{2,4}\s+(.*)$') { $inMake = $Matches[1] -like '作るファイルとクラス*'; $col = -1; continue }
        if (-not $inMake -or $l -notmatch '^\s*\|' -or $l -match '^\s*\|\s*-') { continue }
        $c = $l.Split('|')
        $h = [array]::FindIndex($c, [Predicate[string]] { param($x) $x.Trim() -eq 'ファイル' })
        if ($h -ge 0) { $col = $h; continue }
        if ($col -lt 0 -or $col -ge $c.Count) { continue }
        $cell = $c[$col]
        if ($cell.Trim() -eq '同上' -and $last) { $cell = $last } else { $last = $cell }
        $prefix = ''
        foreach ($sp in [regex]::Matches($cell, '`([^`]+)`')) {
            foreach ($p in (Expand-Span $sp.Groups[1].Value ([ref]$prefix))) {
                $rows.Add([pscustomobject]@{ Id = $r.Id; Line = $i + 1; Path = $p.Replace('\', '/').TrimStart('/'); Plan = "$($r.Dir)/$($r.Id).md" })
            }
        }
    }
}

# 4. フルパスに直す
$allPaths = @($rows.Path | Sort-Object -Unique)
$cache = @{}
function Resolve-FullPath([string]$p) {
    if ($cache.ContainsKey($p)) { return $cache[$p] }
    $lp = $p.ToLowerInvariant()
    $b = ($lp -split '/')[-1]
    $hits = @(if ($repoByName.ContainsKey($b)) { $repoByName[$b] | Where-Object { $_.ToLowerInvariant() -eq $lp -or $_.ToLowerInvariant().EndsWith('/' + $lp) } })
    $res = if ($hits.Count -eq 1) { @($hits[0], '') }
    elseif ($hits.Count -gt 1) { @($p, 'あいまい') }
    else {
        $longer = @($allPaths | Where-Object { $_.Length -gt $p.Length -and $_.ToLowerInvariant().EndsWith('/' + $lp) })
        $tops = @($longer | Where-Object { $x = $_.ToLowerInvariant(); -not ($longer | Where-Object { $_.Length -gt $x.Length -and $_.ToLowerInvariant().EndsWith('/' + $x) }) })
        if ($tops.Count -eq 1) { Resolve-FullPath $tops[0] } elseif ($tops.Count -gt 1) { @($p, 'あいまい') } else { @($p, '') }
    }
    $cache[$p] = $res
    return $res
}
foreach ($row in $rows) {
    $full = Resolve-FullPath $row.Path
    $row | Add-Member -NotePropertyMembers @{ Full = $full[0]; Ambiguous = ($full[1] -eq 'あいまい') }
}

# 5. 重なり
$live = $rows | Where-Object { $q = $req[$_.Id]; $AllStates -or $q.State -eq '未着手' }
$groups = $live | Where-Object { -not $_.Ambiguous } | Group-Object { $_.Full.ToLowerInvariant() } |
    Where-Object { @($_.Group.Id | Sort-Object -Unique).Count -ge 2 }
$result = foreach ($g in $groups) {
    $ids = @($g.Group | Sort-Object { $req[$_.Id].Order } | Select-Object -Expand Id -Unique)
    if ($Group -and -not ($ids | Where-Object { $req[$_].Group -eq $Group })) { continue }
    if ($Id -and $ids -notcontains $Id) { continue }
    $full = $g.Group[0].Full
    $marks = @()
    if ($full -match $registrationRe) { $marks += '登録' }
    if ($full -match '\.meta$') { $marks += 'meta' }
    if (@($ids | ForEach-Object { $req[$_].Group } | Sort-Object -Unique).Count -ge 2) { $marks += 'またぎ' }
    [pscustomobject]@{
        Path  = $full
        Marks = $marks -join ' '
        Ids   = $ids
        Refs  = @($ids | ForEach-Object { $rid = $_; $x = $g.Group | Where-Object Id -eq $rid | Select-Object -First 1; [pscustomobject]@{ Id = $rid; State = $req[$rid].State; Held = $req[$rid].Held; Plan = $x.Plan; Line = $x.Line } })
    }
}
$result = @($result | Sort-Object { $req[$_.Ids[0]].Order }, Path)
$shown = @($result | Where-Object { $IncludeRegistration -or $_.Marks -notmatch '登録' })
$ambiguous = @($live | Where-Object Ambiguous | Select-Object -Expand Path -Unique)

"要件: $($req.Count)  作るファイルの行: $($rows.Count)  重なるファイル: $($result.Count)（登録 $(@($result | Where-Object Marks -match '登録').Count)、またぎ $(@($result | Where-Object Marks -match 'またぎ').Count)）  あいまいな名前: $($ambiguous.Count)"
foreach ($x in $shown) {
    $line = ($x.Refs | ForEach-Object { "$($_.Id)[$($_.State)$(if ($_.Held) { '・保留' })]" }) -join ' '
    "$($x.Path)$(if ($x.Marks) { "  <$($x.Marks)>" })`n    $line"
}
if ($ambiguous.Count) { "あいまいな名前（フルパスで書くと数えられる）: $($ambiguous -join ', ')" }

if ($Markdown) {
    $mdDir = Split-Path -Parent ([IO.Path]::GetFullPath($Markdown))
    $planRel = [IO.Path]::GetRelativePath($mdDir, $planDir).Replace('\', '/')
    $md = [Collections.Generic.List[string]]::new()
    $md.Add('| ファイル | 印 | 要件（作業の計画の行と状態。表の順） |')
    $md.Add('|---|---|---|')
    foreach ($x in $result) {
        $cells = ($x.Refs | ForEach-Object { "[$($_.Id)]($planRel/$($_.Plan)#L$($_.Line))（$($_.State)$(if ($_.Held) { '・保留' })）" }) -join '、'
        $md.Add("| ``$($x.Path)`` | $($x.Marks) | $cells |")
    }
    if ($ambiguous.Count) { $names = ($ambiguous | ForEach-Object { '`' + $_ + '`' }) -join '、'; $md.Add(''); $md.Add("あいまいな名前: $names") }
    [IO.File]::WriteAllText($Markdown, (($md -join "`n") + "`n"), [Text.UTF8Encoding]::new($false))
    "書いた: $Markdown"
}
