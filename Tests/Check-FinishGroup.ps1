# Tools/Finish-Group.ps1 を、一時のリポジトリ、一時の origin（ローカルの bare リポジトリ）、偽の gh で動かし、終了コードと結果を確かめる。
#   (1) push、PR の作成、--merge のマージ、ローカルの main の fast-forward、ブランチの削除の順に行い、FINISH MERGED（0）
#   (2) レビューが残れば、どれも行わずに FINISH REVIEW_PENDING（3）
#   (3) マージできなければ FINISH MERGE_CONFLICT（5）。PR は開いたまま、ローカルの main は変わらない
#   (4) ローカルの main にだけコミットがあれば、push と PR の作成をせずに FINISH BAD_START（2）
#   (5) 同じブランチの開いた PR があれば、作らずに使う
#   (6) origin でマージしたあとに fast-forward だけ失敗したら FINISH MAIN_BUSY（4）。やり直すと、PR を作らずに FINISH MERGED（0）
#   (7) コミットの無いブランチは、マージ済みと扱わない。FINISH BAD_START（2）で、タスクを済みにしない
#   (8) マージのあとに origin のブランチへ push されたコミットがあれば、origin のブランチを消さない
#   (9) マージした要件のうち、レビューしたものだけを「検証済み」にする。条件未達のものは変えない
# 本物の GitHub に触れないため、origin はローカルのフォルダ、gh は PATH の先頭に置いた gh.cmd にする。
# 実行: pwsh -NoProfile -File Tests/Check-FinishGroup.ps1
# 終了コード: 0 = 通った、1 = 食い違いがあった
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$OutputEncoding = [System.Text.Encoding]::UTF8
$root = Split-Path -Parent $PSScriptRoot
$script = Join-Path $root 'Tools/Finish-Group.ps1'
$errors = [System.Collections.Generic.List[string]]::new()
$branch = 'impl/x'
$subject = "$branch をマージした"

$tmp = Join-Path ([System.IO.Path]::GetTempPath()) ("sd-finish-" + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Path $tmp | Out-Null

# 一時のリポジトリだけで完結させる。利用者の設定のフックや署名に左右されないよう、作者と hooksPath を固定する
$env:GIT_AUTHOR_NAME = 'finish-test'; $env:GIT_AUTHOR_EMAIL = 'finish-test@example.invalid'
$env:GIT_COMMITTER_NAME = 'finish-test'; $env:GIT_COMMITTER_EMAIL = 'finish-test@example.invalid'

# 偽の gh。受けた引数を FAKE_GH_LOG に 1 行ずつ書く。PR は FAKE_GH_STATE に「番号 ブランチ 状態」で持つ。
# マージは origin の中で merge-tree と commit-tree で作る。衝突なら終了コード 1
$fakeDir = Join-Path $tmp 'fakebin'
New-Item -ItemType Directory -Path $fakeDir | Out-Null
Set-Content -LiteralPath (Join-Path $fakeDir 'gh.cmd') -Encoding ascii -Value "@echo off`r`npwsh -NoProfile -File `"%~dp0fake-gh.ps1`" %*`r`nexit /b %ERRORLEVEL%`r`n"
Set-Content -LiteralPath (Join-Path $fakeDir 'fake-gh.ps1') -Encoding utf8NoBOM -Value @'
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
Add-Content -LiteralPath $env:FAKE_GH_LOG -Value ($args -join ' ') -Encoding utf8NoBOM
$origin = "$(git remote get-url origin)".Trim()
$prs = @(if (Test-Path -LiteralPath $env:FAKE_GH_STATE) { Get-Content -LiteralPath $env:FAKE_GH_STATE | ForEach-Object { $f = $_ -split ' '; [pscustomobject]@{ N = $f[0]; B = $f[1]; S = $f[2] } } })
function Get-Opt([string]$name) { $i = [array]::IndexOf($script:a, $name); if ($i -ge 0) { $script:a[$i + 1] } else { '' } }
$script:a = $args
function Save { $prs | ForEach-Object { "$($_.N) $($_.B) $($_.S)" } | Set-Content -LiteralPath $env:FAKE_GH_STATE -Encoding utf8NoBOM }
switch ("$($args[0]) $($args[1])") {
    'pr list' {
        $pr = $prs | Where-Object { $_.B -eq (Get-Opt '--head') -and $_.S -eq 'open' } | Select-Object -First 1
        if ($pr) { $pr.N }
        exit 0
    }
    'pr create' {
        # 本物の gh と同じく、main に無いコミットが 1 つも無ければ作れない
        if (-not "$(git -C $origin rev-list -1 "main..$(Get-Opt '--head')")".Trim()) { [Console]::Error.WriteLine('No commits between main and the head branch'); exit 1 }
        $n = "$($prs.Count + 1)"
        $prs += [pscustomobject]@{ N = $n; B = (Get-Opt '--head'); S = 'open' }
        Save
        "https://example.invalid/o/r/pull/$n"
        exit 0
    }
    'pr view' {
        $pr = $prs | Where-Object { $_.N -eq $script:a[2] }
        git -C $origin merge-tree --write-tree main $pr.B *> $null
        if ($LASTEXITCODE -eq 0) { 'MERGEABLE' } else { 'CONFLICTING' }
        exit 0
    }
    'pr merge' {
        $pr = $prs | Where-Object { $_.N -eq $script:a[2] -and $_.S -eq 'open' }
        if (-not $pr) { [Console]::Error.WriteLine('no open pull request'); exit 1 }
        $tree = @(git -C $origin merge-tree --write-tree main $pr.B)
        if ($LASTEXITCODE -ne 0) { [Console]::Error.WriteLine('Pull request is not mergeable'); exit 1 }
        $msg = Get-Opt '--subject'
        if (-not $msg) { $msg = "Merge pull request #$($pr.N)" }
        $commit = "$(git -C $origin commit-tree $tree[0] -p main -p $pr.B -m $msg)".Trim()
        git -C $origin update-ref refs/heads/main $commit
        $pr.S = 'merged'
        Save
        exit 0
    }
}
[Console]::Error.WriteLine("fake gh: unknown command: $($args -join ' ')")
exit 2
'@
$env:PATH = "$fakeDir;$env:PATH"

function Invoke-Git([string]$dir) {
    $out = @(& git -C $dir @args 2>&1 | ForEach-Object { "$_" })
    if ($LASTEXITCODE -ne 0) { throw "git -C $dir $($args -join ' ') が失敗した: $($out -join ' / ')" }
    $out
}

# origin（bare）、作業者の clone（Finish-Group.ps1 を置いた main）、worktree（impl/x に 1 コミット）を作る
function New-Fixture([string]$name, [string]$body) {
    $dir = Join-Path $tmp $name
    $f = [pscustomobject]@{
        Origin = Join-Path $dir 'origin.git'; Seed = Join-Path $dir 'seed'; Repo = Join-Path $dir 'repo'
        Wt = Join-Path $dir 'wt'; Log = Join-Path $dir 'gh-log.txt'; State = Join-Path $dir 'gh-state.txt'
        Tasks = Join-Path $dir 'tasks-log.txt'
    }
    New-Item -ItemType Directory -Path $dir | Out-Null
    Invoke-Git $dir init -q --bare -b main $f.Origin | Out-Null
    Invoke-Git $dir clone -q $f.Origin $f.Seed | Out-Null
    Invoke-Git $f.Seed config core.hooksPath .no-hooks | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $f.Seed 'Tools') | Out-Null
    Copy-Item -LiteralPath $script -Destination (Join-Path $f.Seed 'Tools/Finish-Group.ps1')
    Set-Content -LiteralPath (Join-Path $f.Seed 'a.txt') -Value 'base' -Encoding utf8NoBOM
    Invoke-Git $f.Seed add -A | Out-Null
    Invoke-Git $f.Seed commit -q -m 'base' | Out-Null
    Invoke-Git $f.Seed push -q origin main | Out-Null
    Invoke-Git $dir clone -q $f.Origin $f.Repo | Out-Null
    Invoke-Git $f.Repo config core.hooksPath .no-hooks | Out-Null
    # 偽の Complete-MergedTasks.ps1。呼ばれたことを、受けた引数で tasks-log.txt に残す。Git には入れない
    New-Item -ItemType Directory -Path (Join-Path $f.Repo 'Tools/Docs') | Out-Null
    Set-Content -LiteralPath (Join-Path $f.Repo 'Tools/Docs/Complete-MergedTasks.ps1') -Encoding utf8NoBOM -Value "Add-Content -LiteralPath '$($f.Tasks)' -Value (`$args -join ' ')"
    Invoke-Git $f.Repo worktree add -q -b $branch $f.Wt main | Out-Null
    Set-Content -LiteralPath (Join-Path $f.Wt 'a.txt') -Value 'branch' -Encoding utf8NoBOM
    Invoke-Git $f.Wt add -A | Out-Null
    Invoke-Git $f.Wt commit -q -m 'branch change' -m $body | Out-Null
    $f
}

function Invoke-Finish($f) {
    $env:FAKE_GH_LOG = $f.Log; $env:FAKE_GH_STATE = $f.State
    $out = @(& pwsh -NoProfile -File (Join-Path $f.Repo 'Tools/Finish-Group.ps1') -WorkTree $f.Wt 2>&1 | ForEach-Object { "$_" })
    [pscustomobject]@{ Code = $LASTEXITCODE; Last = ($out | Select-Object -Last 1); Out = $out }
}

function Get-GhLog($f) { @(if (Test-Path -LiteralPath $f.Log) { Get-Content -LiteralPath $f.Log -Encoding utf8 }) }
function Get-OriginRef($f, [string]$ref) { "$(git -C $f.Origin rev-parse -q --verify $ref 2>$null)".Trim() }

function Check([string]$case, [bool]$ok, [string]$what, $r) {
    if ($ok) { return }
    $detail = if ($r) { " / 出力: $(($r.Out | Select-Object -Last 8) -join ' | ')" } else { '' }
    $errors.Add("${case}: $what$detail")
}

try {
    # (1) すべての段を行い、ローカルの main が origin/main と同じになる
    $f = New-Fixture 'merged' 'レビュー待ち: REQ-X1

レビュー済み: REQ-X1'
    $tip = "$(git -C $f.Wt rev-parse HEAD)".Trim()
    $r = Invoke-Finish $f
    Check '(1)' ($r.Code -eq 0 -and $r.Last -eq 'FINISH MERGED') "終了コード 0 と FINISH MERGED でない（$($r.Code)、$($r.Last)）" $r
    $log = Get-GhLog $f
    $kinds = @($log | ForEach-Object { ($_ -split ' ')[0..1] -join ' ' })
    Check '(1)' (($kinds -join ',') -eq 'pr list,pr create,pr merge') "gh の呼び出しの順が違う: $($kinds -join ',')" $null
    Check '(1)' (@($log | Where-Object { $_ -match '^pr merge 1 .*--merge' }).Count -eq 1) 'gh pr merge 1 --merge を呼んでいない' $null
    $originMain = Get-OriginRef $f 'main'
    Check '(1)' ((Get-OriginRef $f 'main^2') -eq $tip) 'マージのコミットの 2 つ目の親が impl/x の先頭でない（push していない）' $null
    Check '(1)' ("$(git -C $f.Repo rev-parse main)".Trim() -eq $originMain) 'ローカルの main が origin/main と違う（fast-forward していない）' $null
    git -C $f.Repo merge-base --is-ancestor $tip main
    Check '(1)' ($LASTEXITCODE -eq 0) 'ローカルの main が impl/x のコミットを含まない' $null
    Check '(1)' ("$(git -C $f.Origin log -1 --format=%s main)".Trim() -eq $subject) "マージのコミットの件名が「$subject」でない" $null
    $tasks = @(if (Test-Path -LiteralPath $f.Tasks) { Get-Content -LiteralPath $f.Tasks })
    Check '(1)' ($tasks.Count -eq 1 -and $tasks[0] -eq "-Branch $branch -Commit $originMain") "Complete-MergedTasks.ps1 を、ブランチとマージのコミットで 1 回呼んでいない: $($tasks -join ' / ')" $null
    Check '(1)' ((Get-OriginRef $f "refs/heads/$branch") -eq '') 'origin に impl/x が残っている' $r
    Check '(1)' (-not "$(git -C $f.Repo branch --list $branch)".Trim()) 'ローカルに impl/x が残っている' $r
    Check '(1)' ("$(git -C $f.Wt rev-parse HEAD)".Trim() -eq $tip) 'worktree の HEAD が変わった' $r

    # (2) レビューが残れば、push も PR も作らない
    $f = New-Fixture 'pending' 'レビュー待ち: REQ-X1'
    $r = Invoke-Finish $f
    Check '(2)' ($r.Code -eq 3 -and $r.Last -eq 'FINISH REVIEW_PENDING') "終了コード 3 と FINISH REVIEW_PENDING でない（$($r.Code)、$($r.Last)）" $r
    Check '(2)' ((Get-GhLog $f).Count -eq 0) "gh を呼んだ: $((Get-GhLog $f) -join ' / ')" $null
    Check '(2)' ((Get-OriginRef $f $branch) -eq '') 'origin に impl/x がある（push した）' $null

    # (3) origin の main が同じ行を変えていて、マージできない
    $f = New-Fixture 'conflict' 'branch'
    Set-Content -LiteralPath (Join-Path $f.Seed 'a.txt') -Value 'other' -Encoding utf8NoBOM
    Invoke-Git $f.Seed commit -q -am 'other change' | Out-Null
    Invoke-Git $f.Seed push -q origin main | Out-Null
    $mainBefore = "$(git -C $f.Repo rev-parse main)".Trim()
    $r = Invoke-Finish $f
    Check '(3)' ($r.Code -eq 5 -and $r.Last -eq 'FINISH MERGE_CONFLICT') "終了コード 5 と FINISH MERGE_CONFLICT でない（$($r.Code)、$($r.Last)）" $r
    Check '(3)' ((Get-OriginRef $f "refs/heads/$branch") -ne '' -and "$(git -C $f.Repo branch --list $branch)".Trim()) 'マージしていない impl/x を消した' $null
    Check '(3)' ("$(git -C $f.Repo rev-parse main)".Trim() -eq $mainBefore) 'ローカルの main が変わった' $null
    $state = @(if (Test-Path -LiteralPath $f.State) { Get-Content -LiteralPath $f.State })
    Check '(3)' (@($state | Where-Object { $_ -match ' open$' }).Count -eq 1) 'PR が開いたままでない' $null

    # (4) ローカルの main にだけコミットがあれば、push と PR の作成をしない
    $f = New-Fixture 'localmain' 'branch'
    Set-Content -LiteralPath (Join-Path $f.Repo 'b.txt') -Value 'local' -Encoding utf8NoBOM
    Invoke-Git $f.Repo add -A | Out-Null
    Invoke-Git $f.Repo commit -q -m 'local only' | Out-Null
    $mainBefore = "$(git -C $f.Repo rev-parse main)".Trim()
    $originBefore = Get-OriginRef $f 'main'
    $r = Invoke-Finish $f
    Check '(4)' ($r.Code -eq 2 -and $r.Last -eq 'FINISH BAD_START') "終了コード 2 と FINISH BAD_START でない（$($r.Code)、$($r.Last)）" $r
    Check '(4)' ((Get-GhLog $f).Count -eq 0) "gh を呼んだ: $((Get-GhLog $f) -join ' / ')" $null
    Check '(4)' ((Get-OriginRef $f $branch) -eq '') 'origin に impl/x がある（push した）' $null
    Check '(4)' ("$(git -C $f.Repo rev-parse main)".Trim() -eq $mainBefore) 'ローカルの main が変わった' $null
    Check '(4)' ((Get-OriginRef $f 'main') -eq $originBefore) 'origin の main が変わった' $null

    # (5) 同じブランチの開いた PR があれば、新しく作らない
    $f = New-Fixture 'reuse' 'branch'
    Set-Content -LiteralPath $f.State -Value "7 $branch open" -Encoding utf8NoBOM
    $r = Invoke-Finish $f
    Check '(5)' ($r.Code -eq 0 -and $r.Last -eq 'FINISH MERGED') "終了コード 0 と FINISH MERGED でない（$($r.Code)、$($r.Last)）" $r
    $log = Get-GhLog $f
    Check '(5)' (@($log | Where-Object { $_ -match '^pr create' }).Count -eq 0) 'PR を新しく作った' $null
    Check '(5)' (@($log | Where-Object { $_ -match '^pr merge 7 ' }).Count -eq 1) '開いた PR 7 をマージしていない' $null

    # (6) ローカルの main の未コミットの変更で fast-forward だけが失敗し、変更を除いてやり直す
    $f = New-Fixture 'retry' 'branch'
    Set-Content -LiteralPath (Join-Path $f.Repo 'a.txt') -Value 'uncommitted' -Encoding utf8NoBOM
    $r = Invoke-Finish $f
    Check '(6)' ($r.Code -eq 4 -and $r.Last -eq 'FINISH MAIN_BUSY') "終了コード 4 と FINISH MAIN_BUSY でない（$($r.Code)、$($r.Last)）" $r
    Check '(6)' ((Get-OriginRef $f "refs/heads/$branch") -ne '') 'fast-forward の前に origin の impl/x を消した' $null
    Invoke-Git $f.Repo checkout -q -- a.txt | Out-Null
    $r = Invoke-Finish $f
    Check '(6)' ((Get-OriginRef $f "refs/heads/$branch") -eq '') 'やり直しのあと、origin に impl/x が残っている' $r
    Check '(6)' ($r.Code -eq 0 -and $r.Last -eq 'FINISH MERGED') "やり直しが終了コード 0 と FINISH MERGED でない（$($r.Code)、$($r.Last)）" $r
    $log = Get-GhLog $f
    Check '(6)' (@($log | Where-Object { $_ -match '^pr create' }).Count -eq 1) "やり直しで gh pr create を呼んだ: $($log -join ' / ')" $null
    Check '(6)' (@($log | Where-Object { $_ -match '^pr merge' }).Count -eq 1) "やり直しで gh pr merge を呼んだ: $($log -join ' / ')" $null
    Check '(6)' ("$(git -C $f.Repo rev-parse main)".Trim() -eq (Get-OriginRef $f 'main')) 'やり直しのあと、ローカルの main が origin/main と違う' $null

    # (7) origin/main から切っただけで、コミットの無いブランチ。origin/main の祖先だが、マージはしていない
    $f = New-Fixture 'nocommit' 'branch'
    Invoke-Git $f.Wt reset -q --hard main | Out-Null
    $originBefore = Get-OriginRef $f 'main'
    $r = Invoke-Finish $f
    Check '(7)' ($r.Code -eq 2 -and $r.Last -eq 'FINISH BAD_START') "終了コード 2 と FINISH BAD_START でない（$($r.Code)、$($r.Last)）" $r
    Check '(7)' (-not (Test-Path -LiteralPath $f.Tasks)) 'Complete-MergedTasks.ps1 を呼んだ' $null
    Check '(7)' ((Get-OriginRef $f 'main') -eq $originBefore) 'origin の main が変わった' $null

    # (8) fast-forward で止まっているあいだに、ほかの人が origin の impl/x に push した
    $f = New-Fixture 'latepush' 'branch'
    Set-Content -LiteralPath (Join-Path $f.Repo 'a.txt') -Value 'uncommitted' -Encoding utf8NoBOM
    $null = Invoke-Finish $f
    Invoke-Git $f.Seed fetch -q origin | Out-Null
    Invoke-Git $f.Seed switch -q $branch | Out-Null
    Invoke-Git $f.Seed commit -q --allow-empty -m 'late' | Out-Null
    Invoke-Git $f.Seed push -q origin $branch | Out-Null
    $late = Get-OriginRef $f "refs/heads/$branch"
    Invoke-Git $f.Repo checkout -q -- a.txt | Out-Null
    $r = Invoke-Finish $f
    Check '(8)' ($r.Code -eq 0 -and $r.Last -eq 'FINISH MERGED') "終了コード 0 と FINISH MERGED でない（$($r.Code)、$($r.Last)）" $r
    Check '(8)' ((Get-OriginRef $f "refs/heads/$branch") -eq $late) 'マージしていないコミットのある origin の impl/x を消した' $r

    # (9) レビューした要件だけが「検証済み」になり、全部済んだまとまりが 完了/ に移る。状態の書き換えは本物のスクリプトで動かす
    $f = New-Fixture 'plans' 'レビュー済み: FR-A, FR-B

レビュー済み: FR-C'
    foreach ($n in 'DocsLib.ps1', 'Set-PlanStatus.ps1', 'Sync-PlanFolders.ps1', 'Update-DocsIndex.ps1', 'Complete-MergedPlans.ps1') {
        Copy-Item -LiteralPath (Join-Path $root "Tools/Docs/$n") -Destination (Join-Path $f.Repo "Tools/Docs/$n")
    }
    $work = Join-Path $f.Repo 'work'
    $open = Join-Path $work '実装計画/未完了'
    New-Item -ItemType Directory -Path $open, (Join-Path $work '仕様書') | Out-Null
    $head = "| 機能名 | ID | 仕様書 | 補足 | 状態 |`n|---|---|---|---|---|`n"
    [System.IO.File]::WriteAllText((Join-Path $open '01_済み.md'), $head + "| A | FR-A | x | あと | 実装済み・未検証 |`n")
    [System.IO.File]::WriteAllText((Join-Path $open '02_途中.md'), $head + "| B | FR-B | x | 条件未達: 精度 | 実装済み・未検証 |`n| C | FR-C | x | | 実装済み・未検証 |`n| D | FR-D | x | | 実装済み・未検証 |`n")
    Invoke-Git $f.Repo init -q -b main $work | Out-Null
    Invoke-Git $work config core.hooksPath .no-hooks | Out-Null
    Invoke-Git $work config core.quotepath false | Out-Null
    Invoke-Git $work add -A | Out-Null
    Invoke-Git $work commit -q -m 'base' | Out-Null
    $r = Invoke-Finish $f
    Check '(9)' ($r.Code -eq 0 -and $r.Last -eq 'FINISH MERGED') "終了コード 0 と FINISH MERGED でない（$($r.Code)、$($r.Last)）" $r
    $doneFile = Join-Path $work '実装計画/完了/01_済み.md'
    Check '(9)' ((Test-Path -LiteralPath $doneFile) -and (Get-Content -LiteralPath $doneFile -Raw) -match 'FR-A .*\| 検証済み \|') 'FR-A が「検証済み」にならないか、まとまりが 完了/ に移っていない' $r
    $left = Get-Content -LiteralPath (Join-Path $open '02_途中.md') -Raw
    Check '(9)' ($left -match 'FR-B .*\| 実装済み・未検証 \|') '条件未達の FR-B の状態を変えた' $r
    Check '(9)' ($left -match 'FR-C .*\| 検証済み \|') '2 つ目の「レビュー済み:」の行の FR-C が「検証済み」にならない' $r
    Check '(9)' ($left -match 'FR-D .*\| 実装済み・未検証 \|') 'レビューしていない FR-D の状態を変えた' $r
    Check '(9)' (@($r.Out | Where-Object { $_ -match '残した: FR-B' }).Count -eq 1) '残した要件 FR-B を出していない' $r}
finally {
    Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue
}

if ($errors.Count -gt 0) {
    $errors | ForEach-Object { Write-Output "FAIL: $_" }
    exit 1
}
Write-Output 'Check-FinishGroup: OK'
exit 0
