# 実装計画の作業の計画（docs/実装計画/<番号>_<名前>/<要件 ID>.md）から、「確認したいこと」の項目を取り出して一覧にする。
# 読み取りだけで、docs は変更しない（D-PH-12、D-PH-13）。
# 実行: pwsh -NoProfile -File docs/tools/Get-PlanQuestions.ps1 [-Group <番号>] [-Summary]
#   既定: すべての作業の計画の「確認したいこと」を、まとまりと要件ごとに出す。
#   -Group 02: まとまりの番号で絞る（例: 02、03）。
#   -Summary: 項目の数だけを、まとまりごとに出す。
param([string]$Group, [switch]$Summary)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'DocsLib.ps1')

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$planDir = Join-Path $root '実装計画'
if (-not (Test-Path -LiteralPath $planDir)) { Write-Output '実装計画のフォルダが無い: docs/実装計画/'; exit 1 }

# 見出しの次の行から、次の見出しまで。項目は「- 」か「1. 」で始まる行（字下げした続きの行は数えない）。
$headingRe = '^###\s*確認したいこと'
$itemRe = '^(?:-|\d+\.)\s+(?<text>.+)$'

$total = 0
foreach ($dir in (Get-ChildItem -LiteralPath $planDir -Directory | Where-Object { $_.Name -match '^\d{2}_' } | Sort-Object Name)) {
    $num = $dir.Name.Substring(0, 2)
    if ($Group -and $num -ne $Group) { continue }
    $groupCount = 0
    $lines = [System.Collections.Generic.List[string]]::new()
    foreach ($f in (Get-ChildItem -LiteralPath $dir.FullName -File -Filter *.md | Sort-Object Name)) {
        $inSection = $false
        $items = [System.Collections.Generic.List[string]]::new()
        foreach ($l in (Read-DocLines $f.FullName)) {
            if ($l -match '^#{1,6}\s') { $inSection = $l -match $headingRe; continue }
            if ($inSection -and $l -match $itemRe) { $items.Add($Matches.text) }
        }
        if ($items.Count -eq 0) { continue }
        $groupCount += $items.Count
        $lines.Add("  $([System.IO.Path]::GetFileNameWithoutExtension($f.Name))（$($items.Count) 件）")
        foreach ($i in $items) { $lines.Add("    - $i") }
    }
    $total += $groupCount
    if ($Summary) {
        Write-Output ('{0,-4} {1,-36} {2} 件' -f $num, $dir.Name.Substring(3), $groupCount)
    } elseif ($groupCount -gt 0) {
        Write-Output "$($dir.Name)（$groupCount 件）"
        $lines | ForEach-Object { Write-Output $_ }
    }
}
Write-Output "合計: $total 件"
