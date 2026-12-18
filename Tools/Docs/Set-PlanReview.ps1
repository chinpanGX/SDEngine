# 作業の計画の冒頭の表に「計画のレビュー」の行を書き、その作業の計画を work にコミットする。
# 直し役が作業の計画に入れた直しも、同じコミットに入る。
# 実行: pwsh -NoProfile -File Tools/Docs/Set-PlanReview.ps1 -Id <要件 ID> -Result <済み|残った> [-Note <コミットの本文>]
#   -Result 済み  : 「済み（<日付>、egm）」と書く。Get-PlanReview.ps1 は、この要件を「済み」と出す。
#   -Result 残った: 「残った（<日付>）」と書く。Get-PlanReview.ps1 は、この要件を「要レビュー」と出す。
#   -Note: コミットの本文。直した指摘と残った指摘を書く。
# 出力: 1 行（<ID>: 計画のレビュー <結果>（work/<パス>））。作業の計画が 1 つに決まらなければ、何も書かずにエラーで終わる。
param(
    [Parameter(Mandatory = $true)][string]$Id,
    [Parameter(Mandatory = $true)][ValidateSet('済み', '残った')][string]$Result,
    [string]$Note = ''
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'DocsLib.ps1')

$work = Get-WorkRoot
$planDir = Join-Path $work '実装計画'
$files = @(Get-PlanGroupDirs $planDir | ForEach-Object { Join-Path $_.FullName "$Id.md" } | Where-Object { Test-Path -LiteralPath $_ })
if ($files.Count -ne 1) { throw "要件 $Id の作業の計画が $($files.Count) 個ある（1 個のはず）。" }
$file = $files[0]

# Set-PlanStatus.ps1 と同じロックで、work へのコミットが重ならないようにする
$mutex = [System.Threading.Mutex]::new($false, 'Global\SDEngine-SetPlanStatus')
try { $null = $mutex.WaitOne() } catch [System.Threading.AbandonedMutexException] { }
try {
    $date = Get-Date -Format 'yyyy-MM-dd'
    $value = if ($Result -eq '済み') { "済み（$date、egm）" } else { "残った（$date）" }
    $row = "| 計画のレビュー | $value |"
    $text = [System.IO.File]::ReadAllText($file, $script:Utf8)
    $lines = [System.Collections.Generic.List[string]]::new([string[]]($text -split "`n"))

    # 冒頭の表（最初の「| 項目 | 内容 |」から続く行）の中で、今の行を置き換えるか、表の終わりに足す
    $start = -1
    for ($i = 0; $i -lt $lines.Count; $i++) { if ($lines[$i] -match '^\|\s*項目\s*\|') { $start = $i; break } }
    if ($start -lt 0) { throw "冒頭の表（| 項目 | 内容 |）が無い: $file" }
    $end = $start
    while ($end + 1 -lt $lines.Count -and $lines[$end + 1] -match '^\|') { $end++ }
    $existing = -1
    for ($i = $start; $i -le $end; $i++) { if ($lines[$i] -match '^\|\s*計画のレビュー\s*\|') { $existing = $i } }
    if ($existing -ge 0) { $lines[$existing] = $row } else { $lines.Insert($end + 1, $row) }

    [System.IO.File]::WriteAllText($file, ($lines -join "`n"), $script:Utf8)
    $rel = Get-RelPath $work $file
    $msg = "計画のレビュー: $Id を「$Result」にした" + $(if ($Note) { "`n`n$Note" } else { '' })
    for ($try = 1; ; $try++) {
        & git -C $work commit -q -m $msg -- $rel
        if ($LASTEXITCODE -eq 0) { break }
        # ほかのコミットと重なると index.lock で落ちるので、そのときだけ少し待ってやり直す
        if ($try -ge 5 -or -not (Test-Path -LiteralPath (Join-Path $work '.git/index.lock'))) { throw "work へのコミットに失敗した: $rel" }
        Start-Sleep -Seconds 2
    }
    Write-Output "$Id`: 計画のレビュー $Result（work/$rel）"
}
finally { $mutex.ReleaseMutex() }
