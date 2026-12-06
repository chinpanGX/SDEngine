# 画像テストの基準画像（Tests/Images）を work/reviews/ に集め、Obsidian で並べて見るページを作る。
# work/reviews/ は生成物で、Git に入れない（.gitignore）。承認は Tests/Images/manifest.json の approved で行う。
# main と、git worktree list に出るすべての worktree の Tests/Images を見る。同じ名前で中身が違う画像は、置き場所ごとに並べる。
param(
    [string]$Root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
)
$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot 'DocsLib.ps1')
$outDir = Join-Path (Get-WorkRoot) 'reviews'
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
        # 置き場所でその PNG を最後に変えたコミットの時刻。未コミットの変更は今の時刻とみなす。
        $rel = "Tests/Images/$($png.Name)"
        $time = if (git -C $t.Path status --porcelain -- $rel) { [DateTimeOffset]::Now.ToUnixTimeSeconds() } else { [long](git -C $t.Path log -1 --format=%ct -- $rel) }
        if ($same) { $same.Places.Add($t.Branch); $same.Time = [Math]::Max($same.Time, $time); continue }
        $places = [System.Collections.Generic.List[string]]::new(); $places.Add($t.Branch)
        $m = $manifest[$name]
        $entries[$name].Add([pscustomobject]@{
            Hash = $hash; Source = $png.FullName; Places = $places; Time = $time
            Approved = if ($m) { [bool]$m.approved } else { $false }
            Gpu = if ($m) { $m.gpu_name } else { '' }; Driver = if ($m) { $m.driver_version } else { '' }
        })
    }
}

$lines = [System.Collections.Generic.List[string]]::new()
$criteria = @{}
# 人の確認のまとまりは、未完了/ か 完了/ のどちらかにある
$humanPlan = Get-PlanGroupFiles (Join-Path (Get-WorkRoot) '実装計画') | Where-Object Name -eq '99_人の確認.md' | Select-Object -First 1
if (-not $humanPlan) { throw '実装計画の 99_人の確認.md が無い' }
foreach ($line in (Get-Content -LiteralPath $humanPlan.FullName -Encoding utf8)) {
    if ($line -match '^\| (?<names>(?:`test_[a-z0-9_]+` )+)\| (?<criterion>.+) \|$') {
        $criterion = $Matches.criterion
        foreach ($name in ($Matches.names.Trim() -split ' ')) {
            $criteria[$name.Trim('`')] = $criterion
        }
    }
}
# 見出しの分け方: 状態（判定待ち、承認済み）の下に種類、その下に画像。
# 同じ名前でより新しくコミットされた版がほかの置き場所にある未承認の版は、古い版として載せない（マージで置き換わるので判定しない）。
function Get-ImageGroup([string]$name) {
    $n = $name -replace '^(test|demo)_', ''
    switch -Regex ($n) {
        '^debug_view_' { return 'デバッグ表示' }
        '^toon_' { return 'トゥーン' }
        '^pp_' { return 'ポストプロセス' }
        '^(cornell_box|sponza_path|outdoor_pt|furnace)' { return 'GI とパストレース' }
        '^(sky_|time_of_day_|aerial_)' { return '空と時刻' }
        '^(taa|upscale_|fxaa)' { return 'アンチエイリアスとアップスケール' }
        '^(shadows|pcss|contact_shadows|rt_shadow|gtao)' { return '影と遮蔽' }
        '^(animation_|skinning_)' { return 'アニメーション' }
        '^(overlay|volume_gizmo|game_view|placement)' { return 'エディタの表示' }
        default { return '基本の描画' }
    }
}
$sections = [ordered]@{ '判定待ち' = [System.Collections.Generic.List[object]]::new(); '承認済み' = [System.Collections.Generic.List[object]]::new() }
$skipped = 0
foreach ($name in $entries.Keys) {
    $newest = ($entries[$name] | Measure-Object -Property Time -Maximum).Maximum
    $i = 0
    foreach ($e in $entries[$name]) {
        $i++
        if (-not $e.Approved -and $e.Time -lt $newest) { $skipped++; continue }
        $file = if ($entries[$name].Count -gt 1) { "$name-$i.png" } else { "$name.png" }
        Copy-Item -LiteralPath $e.Source -Destination (Join-Path $imgDir $file)
        $item = [pscustomobject]@{ Name = $name; Entry = $e; File = $file; Group = Get-ImageGroup $name }
        $key = if ($e.Approved) { '承認済み' } else { '判定待ち' }
        $sections[$key].Add($item)
    }
}

$lines.Add('# 画像テストの基準画像')
$lines.Add('')
$lines.Add("生成物（Tools/Docs/Update-ImageReview.ps1、$(Get-Date -Format 'yyyy-MM-dd HH:mm')）。手で書き換えない。承認は、置き場所の Tests/Images/manifest.json の approved を true にする。")
$lines.Add('')
$lines.Add("「判定待ち」の画像ごとに「見る場所」を確認し、[画像の承認基準](../$(Get-RelPath (Get-WorkRoot) $humanPlan.FullName)#画像の承認基準) に従って承認・差し戻し・保留を選ぶ。同じ名前の新しい版がほかの置き場所にある未承認の古い版（$skipped 件）は載せない。")
$lines.Add('')
foreach ($key in $sections.Keys) { $lines.Add("- [[#$key]]: $($sections[$key].Count) 件") }
foreach ($key in $sections.Keys) {
    $lines.Add('')
    $lines.Add("## $key")
    foreach ($g in ($sections[$key] | Group-Object Group | Sort-Object Name)) {
        $lines.Add('')
        $lines.Add("### $($g.Name)")
        foreach ($item in $g.Group) {
            $e = $item.Entry
            $lines.Add('')
            $lines.Add("#### $($item.Name)（$($e.Places -join '、')）")
            $lines.Add('')
            if ($criteria.ContainsKey($item.Name)) {
                $lines.Add("見る場所: $($criteria[$item.Name])")
            } else {
                $lines.Add('見る場所は [検証仕様 §3.8](../仕様書/品質/40_検証.md) と対応する要件の受け入れ条件で確認する。')
            }
            $lines.Add('')
            $lines.Add("- 最後のコミット: $([DateTimeOffset]::FromUnixTimeSeconds($e.Time).LocalDateTime.ToString('yyyy-MM-dd HH:mm'))、GPU: $($e.Gpu)、ドライバ: $($e.Driver)")
            $lines.Add('')
            $lines.Add("![[images/$($item.File)]]")
        }
    }
}
$md = Join-Path $outDir '画像の承認.md'
[System.IO.File]::WriteAllText($md, ($lines -join "`n") + "`n", [System.Text.UTF8Encoding]::new($false))
Write-Output "画像 $($entries.Count) 種類 → $md"
