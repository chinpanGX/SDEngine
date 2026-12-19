# 実装計画のまとまりを、済んだかどうかで 実装計画/未完了/ と 実装計画/完了/ に分けて置く。どこまで済んだかを、ファイルを開かずにフォルダで見分けるため。
# 表の行が 1 つ以上あり、全行が「検証済み」か「承認済み」のまとまりは 完了/、ほかと 00 は 未完了/ に置く。まとまりのファイル（NN_名前.md）と、要件ごとの作業の計画のフォルダ（NN_名前/）を一緒に移す。
# 移したら、work の文書（1次情報/ も、リンク先だけは直してよいので含む）の中の、移したものへのリンクと、移したファイルからのリンクを直し、index.md を作り直して、work にコミットする。
# 実行: pwsh -NoProfile -File Tools/Docs/Sync-PlanFolders.ps1 [-NoCommit] [-DryRun] [-WorkRoot <フォルダ>]
#   -NoCommit: 移してリンクを直すが、コミットしない
#   -DryRun: 何も変えず、移すまとまりと直すリンクの数だけを出す
#   -WorkRoot: work の代わりに扱うフォルダ（検査用。省くと main の work/）
# Set-PlanStatus.ps1 が状態を書き換えたあとに呼ぶ。移したまとまりだけを 1 行ずつ出す（移すものが無ければ何も出さない）。
param([switch]$NoCommit, [switch]$DryRun, [string]$WorkRoot)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'DocsLib.ps1')

$work = if ($WorkRoot) { $WorkRoot } else { Get-WorkRoot }
$planDir = Join-Path $work '実装計画'
$rowRe = '^\|[^|]*\|[^|]*\|[^|]*\|[^|]*\|\s*(?<state>未着手|実装済み・未検証|検証済み|承認済み)\s*\|\s*$'

# 1. 移すものを決める（実装計画/ の直下に残ったまとまりも、ここで振り分ける）
$moves = [System.Collections.Generic.List[object]]::new()
$names = [System.Collections.Generic.List[string]]::new()
$groups = @(Get-ChildItem -LiteralPath $planDir -File -Filter *.md | Where-Object Name -match '^\d{2}_') + @(Get-PlanGroupFiles $planDir)
foreach ($f in $groups) {
    $states = @(Read-DocLines $f.FullName | ForEach-Object { if ($_ -match $rowRe) { $Matches.state } })
    # 00（全体を通して守るもの）は、どのまとまりを作るときにも読むので、全行が済んでも移さない
    $done = $f.Name -notmatch '^00_' -and $states.Count -gt 0 -and -not ($states | Where-Object { $_ -notin '検証済み', '承認済み' })
    $to = Join-Path $planDir $(if ($done) { '完了' } else { '未完了' })
    if ($f.DirectoryName -eq $to) { continue }
    $moves.Add([pscustomobject]@{ Old = $f.FullName; New = Join-Path $to $f.Name })
    $dir = Join-Path $f.DirectoryName $f.BaseName
    if (Test-Path -LiteralPath $dir) { $moves.Add([pscustomobject]@{ Old = $dir; New = Join-Path $to $f.BaseName }) }
    $names.Add("$($f.BaseName) → $(Split-Path $to -Leaf)/")
}
if ($moves.Count -eq 0) { return }

function Get-MovedPath([string]$Path) {
    foreach ($m in $moves) {
        if ($Path -eq $m.Old) { return $m.New }
        if ($Path.StartsWith($m.Old + '\', [System.StringComparison]::OrdinalIgnoreCase)) { return $m.New + $Path.Substring($m.Old.Length) }
    }
    $Path
}

# 2. 直した本文を、何も変えないうちに全部作る（途中の例外で、半端に書き換えないため）
$linkRe = '\]\((?<t>[^)\s#]*)(?<f>#[^)\s]*)?\)'
$rewrites = [System.Collections.Generic.List[object]]::new()
$linkCount = 0
$docs = Get-ChildItem -LiteralPath $work -Recurse -File -Filter *.md |
    Where-Object { (Get-RelPath $work $_.FullName) -notmatch '^\.' }
foreach ($d in $docs) {
    $oldDir = $d.DirectoryName
    $newPath = Get-MovedPath $d.FullName
    $newDir = Split-Path -Parent $newPath
    $text = [System.IO.File]::ReadAllText($d.FullName, $script:Utf8)
    $n = 0
    $out = $text -replace $linkRe, {
        $t = $_.Groups['t'].Value
        if (-not $t -or $t -match '^[A-Za-z][A-Za-z0-9+.-]*:') { return $_.Value }  # ページの中の見出しと URL
        $abs = [System.IO.Path]::GetFullPath((Join-Path $oldDir $t))
        $newAbs = Get-MovedPath $abs
        if ($newAbs -eq $abs -and $newDir -eq $oldDir) { return $_.Value }
        $script:n++
        '](' + ([System.IO.Path]::GetRelativePath($newDir, $newAbs) -replace '\\', '/') + $_.Groups['f'].Value + ')'
    }
    if ($out -ceq $text) { continue }
    if ([string]::IsNullOrWhiteSpace($out)) { throw "直した本文が空: $($d.FullName)" }
    $linkCount += $n
    $rewrites.Add([pscustomobject]@{ Path = $newPath; Text = $out })
}

if ($DryRun) {
    $names | ForEach-Object { Write-Output $_ }
    Write-Output "下見: まとまり $($names.Count) 個、リンクを直すファイル $($rewrites.Count) 個（リンク $linkCount 個）。何も変えていない。"
    return
}

# 3. 移す（git の外のファイルは、そのまま移す）
foreach ($m in $moves) {
    $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $m.New)
    & git -C $work mv -k -- (Get-RelPath $work $m.Old) (Get-RelPath $work $m.New)
    if (Test-Path -LiteralPath $m.Old) { Move-Item -LiteralPath $m.Old -Destination $m.New }
}

# 4. 直した本文を書く
foreach ($r in $rewrites) { [System.IO.File]::WriteAllText($r.Path, $r.Text, $script:Utf8) }

& (Join-Path $PSScriptRoot 'Update-DocsIndex.ps1') -WorkRoot $work | Out-Null
$names | ForEach-Object { Write-Output "実装計画: $_" }
if ($NoCommit) { return }

# 5. 移したもの、リンクを直したファイル、生成物だけを、work にコミットする（利用者のほかの未コミットの変更を混ぜないため）
# add には今あるパスだけを渡す（消えた元のパスを渡すと、add が失敗して git の外だったファイルが入らない）。
# 移した元のパスは、HEAD にあるときだけコミットに渡す（git に無いパスを渡すと、コミットが失敗する）
$added = @($moves | ForEach-Object { Get-RelPath $work $_.New }) + @($rewrites | ForEach-Object { Get-RelPath $work $_.Path }) + @('index.md', '要件一覧.md') | Sort-Object -Unique
$removed = @($moves | ForEach-Object { Get-RelPath $work $_.Old } | Where-Object { & git -C $work ls-tree -r --name-only HEAD -- $_ })
$paths = @($added) + $removed
& git -C $work add -A -- $added
if ($LASTEXITCODE -ne 0) { throw 'work への git add に失敗した（実装計画のフォルダ分け）' }
$msg = "実装計画: まとまりを済んだかどうかでフォルダに分けた`n`n" + ($names -join "`n")
for ($try = 1; ; $try++) {
    & git -C $work commit -q -m $msg -- $paths
    if ($LASTEXITCODE -eq 0) { break }
    # ほかのコミットと重なると index.lock で落ちるので、そのときだけ少し待ってやり直す
    if ($try -ge 5 -or -not (Test-Path -LiteralPath (Join-Path $work '.git/index.lock'))) { throw 'work へのコミットに失敗した（実装計画のフォルダ分け）' }
    Start-Sleep -Seconds 2
}
