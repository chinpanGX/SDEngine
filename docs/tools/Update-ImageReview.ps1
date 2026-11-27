# 画像テストの基準画像（Tests/Images）を docs/reviews/ に集め、Obsidian で並べて見るページを作る。
# docs/reviews/ は生成物で、Git に入れない（.gitignore）。承認は Tests/Images/manifest.json の approved で行う。
# main と、git worktree list に出るすべての worktree の Tests/Images を見る。同じ名前で中身が違う画像は、置き場所ごとに並べる。
param(
    [string]$Root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
)
$ErrorActionPreference = 'Stop'

$outDir = Join-Path $Root 'docs/reviews'
$imgDir = Join-Path $outDir 'images'
if (Test-Path -LiteralPath $imgDir) { Remove-Item -LiteralPath $imgDir -Recurse -Force }
New-Item -ItemType Directory -Force -Path $imgDir | Out-Null

# worktree の一覧（パスとブランチ）
$trees = @()
$cur = $null
foreach ($line in (git -C $Root worktree list --porcelain)) {
    if ($line -like 'worktree *') { $cur = [ordered]@{ Path = $line.Substring(9); Branch = '(detached)' }; $trees += $cur }
    elseif ($line -like 'branch *') { $cur.Branch = $line.Substring(7) -replace '^refs/heads/', '' }
}

# 画像の名前 → 置き場所ごとの { ハッシュ、承認、ファイル }
$entries = [ordered]@{}
foreach ($t in $trees) {
    $dir = Join-Path $t.Path 'Tests/Images'
    if (-not (Test-Path -LiteralPath $dir)) { continue }
    $manifest = @{}
    $mf = Join-Path $dir 'manifest.json'
    if (Test-Path -LiteralPath $mf) {
        $json = Get-Content -LiteralPath $mf -Raw -Encoding utf8 | ConvertFrom-Json
        foreach ($p in $json.images.PSObject.Properties) { $manifest[$p.Name] = $p.Value }
    }
    foreach ($png in (Get-ChildItem -LiteralPath $dir -File -Filter *.png | Sort-Object Name)) {
        $name = $png.BaseName
        if (-not $entries.Contains($name)) { $entries[$name] = [System.Collections.Generic.List[object]]::new() }
        $hash = (Get-FileHash -LiteralPath $png.FullName -Algorithm SHA256).Hash
        $same = $entries[$name] | Where-Object { $_.Hash -eq $hash } | Select-Object -First 1
        if ($same) { $same.Places.Add($t.Branch); continue }
        $places = [System.Collections.Generic.List[string]]::new(); $places.Add($t.Branch)
        $m = $manifest[$name]
        $entries[$name].Add([pscustomobject]@{
            Hash = $hash; Source = $png.FullName; Places = $places
            Approved = if ($m) { [bool]$m.approved } else { $false }
            Gpu = if ($m) { $m.gpu_name } else { '' }; Driver = if ($m) { $m.driver_version } else { '' }
        })
    }
}

$lines = [System.Collections.Generic.List[string]]::new()
$criteria = @{}
foreach ($line in (Get-Content -LiteralPath (Join-Path $Root 'docs/実装計画/99_人の確認.md') -Encoding utf8)) {
    if ($line -match '^\| (?<names>(?:`test_[a-z0-9_]+` )+)\| (?<criterion>.+) \|$') {
        $criterion = $Matches.criterion
        foreach ($name in ($Matches.names.Trim() -split ' ')) {
            $criteria[$name.Trim('`')] = $criterion
        }
    }
}
$lines.Add('# 画像テストの基準画像')
$lines.Add('')
$lines.Add("生成物（docs/tools/Update-ImageReview.ps1、$(Get-Date -Format 'yyyy-MM-dd HH:mm')）。手で書き換えない。承認は、置き場所の Tests/Images/manifest.json の approved を true にする。")
$lines.Add('')
$lines.Add('候補ごとに「見る場所」を確認し、[画像の承認基準](../実装計画/99_人の確認.md#画像の承認基準) に従って承認・差し戻し・保留を選ぶ。')
$lines.Add('')
$lines.Add('| 画像 | 承認 | 置き場所 |')
$lines.Add('|---|---|---|')
foreach ($name in $entries.Keys) {
    foreach ($e in $entries[$name]) { $lines.Add("| $name | $(if ($e.Approved) { '済み' } else { '未' }) | $($e.Places -join '、') |") }
}
foreach ($name in $entries.Keys) {
    $lines.Add('')
    $lines.Add("## $name")
    $lines.Add('')
    if ($criteria.ContainsKey($name)) {
        $lines.Add("見る場所: $($criteria[$name])")
    } else {
        $lines.Add('見る場所は [検証仕様 §3.8](../仕様書/品質/40_検証.md) と対応する要件の受け入れ条件で確認する。')
    }
    $i = 0
    foreach ($e in $entries[$name]) {
        $i++
        $file = if ($entries[$name].Count -gt 1) { "$name-$i.png" } else { "$name.png" }
        Copy-Item -LiteralPath $e.Source -Destination (Join-Path $imgDir $file)
        $lines.Add('')
        $lines.Add("- 承認: $(if ($e.Approved) { '済み' } else { '未' })、置き場所: $($e.Places -join '、')、GPU: $($e.Gpu)、ドライバ: $($e.Driver)")
        $lines.Add('')
        $lines.Add("![[images/$file]]")
    }
}
$md = Join-Path $outDir '画像の承認.md'
[System.IO.File]::WriteAllText($md, ($lines -join "`n") + "`n", [System.Text.UTF8Encoding]::new($false))
Write-Output "画像 $($entries.Count) 種類 → $md"
