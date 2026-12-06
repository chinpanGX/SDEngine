# 作業の計画の「先に要るもの」がそろっていて、今すぐ作れる「未着手」の要件を出す（D-PH-34）。
# -Root の worktree の実装計画の表で状態を見る。先に要るものの要件が、どれも「未着手」でなければ、そろっているとみなす。
# 「先に要るもの」の節が無い作業の計画は、本文に出てくる ID のうち、表で自分より前にあるもの（D-PH-14）を先に要るものとみなす。
# 表に無い ID（00 の要件、仕様書だけの ID）は、そろっているとみなす。保留（補足に「保留:」）の要件は出さない。
# 状態の欄は main の work/ の 1 か所だけなので、「未着手」でない先に要るものも、その ID を書いたコミットが -Root の HEAD から辿れなければ、そろっていないとみなす
# （別の worktree の未マージのブランチで作った要件を、そろったと見ないため）。
# 未確定事項（work/未確定事項/ の ### P-xx-yy）に残る ID を、仕様書の要件の行、実装計画の表の行、作業の計画のどれかで参照する要件は出さず、
# 末尾に「未確定で飛ばす: <まとまり> <ID> <機能名> <P-ID>,...」で別に出す。
param(
    [string]$Root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path,
    [string]$Group,          # 例: 03。省略するとすべてのまとまり
    [string[]]$Exclude = @() # 別の worktree で作っている要件など、出さない ID
)
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
. (Join-Path $PSScriptRoot 'DocsLib.ps1')
$planDir = Join-Path (Get-WorkRoot) '実装計画'
$pendingIds = @(Get-ChildItem -LiteralPath (Join-Path (Get-WorkRoot) '未確定事項') -Recurse -File -Filter '*.md' -ErrorAction SilentlyContinue |
    ForEach-Object { Get-PendingId (Read-DocLines $_.FullName) } | Where-Object { $_ -match '^P-\d' } | Sort-Object -Unique)
$pendingRe = if ($pendingIds.Count -gt 0) { '(?<![A-Z0-9-])(?:' + (($pendingIds | ForEach-Object { [regex]::Escape($_) }) -join '|') + ')(?![0-9-])' }
$specLines = if ($pendingRe) { @(Get-ChildItem -LiteralPath (Join-Path (Get-WorkRoot) '仕様書') -Recurse -File -Filter '*.md' |
    ForEach-Object { Read-DocLines $_.FullName } | Where-Object { $_ -match '^\s*\|' -and $_ -match $pendingRe }) } else { @() }
$skipped = [System.Collections.Generic.List[string]]::new()
$log = (& git -C $Root log HEAD --format=%B) -join "`n"
if ($LASTEXITCODE -ne 0) { throw "git log に失敗した: $Root" }
$reached = @{}
function Test-Reached([string]$id) {
    if (-not $reached.ContainsKey($id)) { $reached[$id] = $log -match ('(?<![A-Z0-9-])' + [regex]::Escape($id) + '(?![A-Z0-9]|-[0-9A-Z])') }
    $reached[$id]
}

# 表の行: | 機能名 | ID | 仕様書 | 作業の計画と補足 | 状態 |
$status = @{}; $index = @{}; $order = [System.Collections.Generic.List[object]]::new()
foreach ($f in (Get-ChildItem -LiteralPath $planDir -File -Filter '*.md' | Where-Object { $_.Name -match '^\d{2}_' } | Sort-Object Name)) {
    $g = $f.Name.Substring(0, 2)
    foreach ($line in (Get-Content -LiteralPath $f.FullName -Encoding utf8)) {
        if ($line -notmatch '^\|') { continue }
        $cells = $line.Trim().Trim('|').Split('|') | ForEach-Object { $_.Trim() }
        if ($cells.Count -lt 5) { continue }
        $id = $cells[1]
        if ($id -notmatch '^(FR|NFR)-[A-Z0-9-]+$') { continue }
        if ($status.ContainsKey($id)) { continue }  # 要件の表の行（最初に出る行）だけを使う
        $st = $cells[$cells.Count - 1]
        $status[$id] = $st
        $index[$id] = $order.Count
        $order.Add([pscustomobject]@{ Group = $g; Id = $id; Name = $cells[0]; Status = $st; Held = ($cells[3] -match '保留:'); Dir = $f.BaseName; Line = $line })
    }
}

foreach ($r in $order) {
    if ($Group -and $r.Group -ne $Group) { continue }
    if ($r.Status -ne '未着手' -or $r.Held -or $Exclude -contains $r.Id) { continue }
    $planFile = Join-Path $planDir (Join-Path $r.Dir "$($r.Id).md")
    $missing = @()
    $lines = if (Test-Path -LiteralPath $planFile) { @(Get-Content -LiteralPath $planFile -Encoding utf8) } else { @() }
    if ($pendingRe) {
        $idCell = '\|\s*(?:\*\*)?' + [regex]::Escape($r.Id) + '(?:\*\*)?\s*\|'
        $text = @($r.Line) + $lines + @($specLines | Where-Object { $_ -match $idCell })
        $refs = @([regex]::Matches(($text -join "`n"), $pendingRe) | ForEach-Object { $_.Value } | Sort-Object -Unique)
        if ($refs.Count -gt 0) { $skipped.Add("未確定で飛ばす: $($r.Group) $($r.Id) $($r.Name) $($refs -join ',')"); continue }
    }
    if ($lines.Count -gt 0) {
        $hasSection = [bool]($lines | Where-Object { $_ -match '^#+\s*先に要るもの' })
        $in = -not $hasSection
        foreach ($line in $lines) {
            if ($hasSection) {
                if ($line -match '^#+\s*先に要るもの') { $in = $true; continue }
                if ($in -and $line -match '^#') { break }
                if (-not $in) { continue }
            }
            foreach ($m in [regex]::Matches($line, '(?<![A-Z0-9-])(?:FR|NFR)-[A-Z0-9]+(?:-[0-9A-Z]+)*(?![A-Z0-9])')) {
                $p = $m.Value
                if ($p -eq $r.Id -or -not $status.ContainsKey($p)) { continue }
                if ($order[$index[$p]].Group -eq '00') { continue }  # 00 は作るときに当てはめる決まりで、状態は変わらない
                if (-not $hasSection -and $index[$p] -ge $index[$r.Id]) { continue }
                if (($status[$p] -eq '未着手' -or -not (Test-Reached $p)) -and $missing -notcontains $p) { $missing += $p }
            }
        }
    }
    if ($missing.Count -eq 0) { Write-Output "$($r.Group) $($r.Id) $($r.Name)" }
}
$skipped | Write-Output
