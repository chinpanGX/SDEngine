# Tools/Finish-Group.ps1 を、一時のリポジトリ、一時の origin（ローカルの bare リポジトリ）、偽の gh で動かし、終了コードと結果を確かめる。
#   (1) push、PR の作成、--merge のマージ、ローカルの main の fast-forward の順に行い、FINISH MERGED（0）
#   (2) レビューが残れば、どれも行わずに FINISH REVIEW_PENDING（3）
#   (3) マージできなければ FINISH MERGE_CONFLICT（5）。PR は開いたまま、ローカルの main は変わらない
#   (4) ローカルの main にだけコミットがあれば、push と PR の作成をせずに FINISH BAD_START（2）
#   (5) 同じブランチの開いた PR があれば、作らずに使う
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
    $r = Invoke-Finish $f
    Check '(1)' ($r.Code -eq 0 -and $r.Last -eq 'FINISH MERGED') "終了コード 0 と FINISH MERGED でない（$($r.Code)、$($r.Last)）" $r
    $log = Get-GhLog $f
    $kinds = @($log | ForEach-Object { ($_ -split ' ')[0..1] -join ' ' })
    Check '(1)' (($kinds -join ',') -eq 'pr list,pr create,pr merge') "gh の呼び出しの順が違う: $($kinds -join ',')" $null
    Check '(1)' (@($log | Where-Object { $_ -match '^pr merge 1 .*--merge' }).Count -eq 1) 'gh pr merge 1 --merge を呼んでいない' $null
    $originMain = Get-OriginRef $f 'main'
    Check '(1)' ((Get-OriginRef $f $branch) -ne '') 'origin に impl/x が無い（push していない）' $null
    Check '(1)' ("$(git -C $f.Repo rev-parse main)".Trim() -eq $originMain) 'ローカルの main が origin/main と違う（fast-forward していない）' $null
    git -C $f.Repo merge-base --is-ancestor $branch main
    Check '(1)' ($LASTEXITCODE -eq 0) 'ローカルの main が impl/x のコミットを含まない' $null
    Check '(1)' ("$(git -C $f.Origin log -1 --format=%s main)".Trim() -eq $subject) "マージのコミットの件名が「$subject」でない" $null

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
}
finally {
    Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue
}

if ($errors.Count -gt 0) {
    $errors | ForEach-Object { Write-Output "FAIL: $_" }
    exit 1
}
Write-Output 'Check-FinishGroup: OK'
exit 0
