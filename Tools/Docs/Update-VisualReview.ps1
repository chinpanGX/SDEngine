# ビジュアルテストの組（Off・On・調整）を、Obsidian で横に並べて見るページを作る。
#   pwsh -NoProfile -File Tools/Docs/Update-VisualReview.ps1 [-Root <worktree>]
# Tests/Images/Visual の画像を work/reviews/visual/ に写し、work/reviews/ビジュアルテストの承認.md に、
# 機能、項目の順で並べる。判定は Build/visual/<機能>/<項目>.json（Tools/Test-Images.ps1 が回した結果）から読む。
# 承認は組ごとで、Tests/Images/Visual/manifest.json の approved。
param([string]$Root = (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)))
$ErrorActionPreference = 'Stop'

$visualRoot = Join-Path $Root 'Tests\Images\Visual'
$manifestPath = Join-Path $visualRoot 'manifest.json'
. (Join-Path $PSScriptRoot 'DocsLib.ps1')
$reviews = Join-Path (Get-WorkRoot) 'reviews'
$copyRoot = Join-Path $reviews 'visual'
$page = Join-Path $reviews 'ビジュアルテストの承認.md'

$items = @()
if (Test-Path -LiteralPath $manifestPath) {
    $items = @((Get-Content -Raw -Encoding utf8 $manifestPath | ConvertFrom-Json).images.PSObject.Properties | Sort-Object Name)
}
# 消えた項目の画像を残さないように、写しは毎回作り直す。
if (Test-Path -LiteralPath $copyRoot) { Remove-Item -LiteralPath $copyRoot -Recurse -Force }
New-Item -ItemType Directory -Force $copyRoot | Out-Null

$lines = [System.Collections.Generic.List[string]]::new()
$lines.Add('# ビジュアルテストの承認')
$lines.Add('')
$lines.Add('生成物（`Tools/Docs/Update-VisualReview.ps1`）。手で書き換えない。')
$lines.Add('')
$lines.Add('承認は組ごとに行う。`Tests/Images/Visual/manifest.json` の `<機能>/<項目>` の `approved` を `true` にする。応答の検査が FAIL の組は承認できない。')
$lines.Add('')
if ($items.Count -eq 0) { $lines.Add('ビジュアルテストの項目が無い。'); $lines.Add('') }

$feature = ''
$blocked = 0
foreach ($entry in $items) {
    $key = $entry.Name
    $parts = $key -split '/', 2
    if ($parts[0] -ne $feature) {
        $feature = $parts[0]
        $lines.Add("## $feature")
        $lines.Add('')
    }
    $lines.Add("### $($parts[1])")
    $lines.Add('')

    # 並べる順は、項目の JSON の variants の順（Off、On、調整）。項目の JSON が無ければ名前の順。
    $source = Join-Path $visualRoot $key
    $itemPath = Join-Path $Root "Tests\Scenes\visual\$key.json"
    $variants = @()
    if (Test-Path -LiteralPath $itemPath) {
        $variants = @((Get-Content -Raw -Encoding utf8 $itemPath | ConvertFrom-Json).variants | ForEach-Object { "$($_.name)" } |
                Where-Object { Test-Path -LiteralPath (Join-Path $source "$_.png") })
    }
    if ($variants.Count -eq 0 -and (Test-Path -LiteralPath $source)) {
        $variants = @(Get-ChildItem -LiteralPath $source -Filter *.png | Sort-Object Name | ForEach-Object BaseName)
    }
    if ($variants.Count -eq 0) {
        $lines.Add('画像が無い。')
        $lines.Add('')
        continue
    }
    New-Item -ItemType Directory -Force (Join-Path $copyRoot $parts[0]) | Out-Null
    Copy-Item -LiteralPath $source -Destination (Join-Path $copyRoot $key) -Recurse

    $lines.Add('| ' + ($variants -join ' | ') + ' |')
    $lines.Add('|' + ('---|' * $variants.Count))
    $lines.Add('| ' + (($variants | ForEach-Object { "![[visual/$key/$_.png]]" }) -join ' | ') + ' |')
    $lines.Add('')

    $approved = if ($entry.Value.approved -eq $true) { '承認済み' } else { '承認待ち' }
    $reportPath = Join-Path $Root "Build\visual\$key.json"
    if (Test-Path -LiteralPath $reportPath) {
        $report = Get-Content -Raw -Encoding utf8 $reportPath | ConvertFrom-Json
        $perImage = ($report.images | ForEach-Object { "$($_.variant) $($_.vrt)" }) -join '、'
        $lines.Add("- VRT: $($report.vrt)（$perImage）")
        foreach ($response in $report.responses) {
            $verdict = if ($response.passed) { 'pass' } else { 'fail' }
            # 同じ画像の中の領域どうしの比較では、値ごとに領域の名前も出す
            $isMultiRegion = @($response.regions | Select-Object -Unique).Count -gt 1
            $values = ($response.values | ForEach-Object {
                    $label = if ($isMultiRegion) { "$($_.variant) の $($_.region)" } else { $_.variant }
                    '{0} {1:0.####}' -f $label, $_.value
                }) -join ' < '
            $lines.Add("- 応答の検査: $verdict（$(if ($isMultiRegion) { '領域どうし' } else { $response.region }) の $($response.metric): $values。閾値は相対で $('{0:0.####}' -f $response.threshold)）")
        }
        if ($report.debug_layer_messages -gt 0) { $lines.Add("- Debug Layer のメッセージ: $($report.debug_layer_messages) 件") }
        if ($report.response -notin 'pass', 'none') {
            $approved = '**承認できない**（応答の検査が FAIL。パラメータが絵に効いていない）'
            $blocked++
        }
    }
    else {
        $lines.Add('- 判定: 未実行（`Tools/Test-Images.ps1` を回すと出る）')
    }
    $lines.Add("- 承認: $approved")
    $lines.Add("- 撮った GPU: $($entry.Value.gpu_name)（ドライバ $($entry.Value.driver_version)）")
    $lines.Add('')
}

[System.IO.File]::WriteAllText($page, (($lines -join "`n").TrimEnd() + "`n"), [System.Text.UTF8Encoding]::new($false))
Write-Host "ビジュアルテストの承認のページを書いた: $page（$($items.Count) 組、承認できない組 $blocked）"
