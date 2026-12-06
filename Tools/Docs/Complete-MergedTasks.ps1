# main へのマージで、マージしたブランチのタスク（work/タスク/未着手/ の「ブランチ:」が同じもの）を「済み」にして work/タスク/完了/ に移し、work リポジトリにコミットする。
# .githooks/post-merge と .githooks/post-commit（衝突を解いたマージのコミット）が -Hook で呼ぶ。手で呼ぶときは -Branch と -Commit を渡す。
# 実行: pwsh -NoProfile -File Tools/Docs/Complete-MergedTasks.ps1 [-Hook post-merge|post-commit] [-Branch <ブランチ>] [-Commit <マージのコミット>]
# main 以外へのマージと、ブランチの分からないマージ（git pull など）では何もしない。済み・やめたのタスクは変えない。
param(
    [ValidateSet('', 'post-merge', 'post-commit')][string]$Hook = '',
    [string]$Branch = '',
    [string]$Commit = ''
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'DocsLib.ps1')

if ($Hook) {
    if ((& git rev-parse --abbrev-ref HEAD) -ne 'main') { return }
    if ($Hook -eq 'post-merge') {
        # reflog の 1 行目は「merge <ブランチ>: Merge made by ...」か「merge <ブランチ>: Fast-forward」。git pull は「pull: ...」
        $m = [regex]::Match((& git reflog -1 --format=%gs HEAD), '^merge (?<b>[^:]+):')
    }
    else {
        # 衝突を解いたあとのマージのコミット。ふつうのコミットは親が 1 つなので見ない
        & git rev-parse -q --verify 'HEAD^2' *> $null
        if ($LASTEXITCODE -ne 0) { return }
        $m = [regex]::Match((& git log -1 --format=%s), "^Merge branch '(?<b>[^']+)'")
    }
    if (-not $m.Success) { return }
    $Branch = $m.Groups['b'].Value
    $Commit = (& git rev-parse HEAD).Trim()
}
if (-not $Branch -or -not $Commit) { throw '-Hook か、-Branch と -Commit を渡す' }

$work = Get-WorkRoot
$taskDir = Join-Path $work 'タスク/未着手'
$doneDir = Join-Path $work 'タスク/完了'
if (-not (Test-Path -LiteralPath $taskDir)) { return }
$short = $Commit.Substring(0, [Math]::Min(8, $Commit.Length))

$done = @()
$paths = @()
foreach ($f in (Get-ChildItem -LiteralPath $taskDir -File -Filter *.md)) {
    $text = [System.IO.File]::ReadAllText($f.FullName, $script:Utf8)
    # 先頭の --- と --- の間（状態、ブランチ、完了のコミット）だけを見て書き換える
    $fm = [regex]::Match($text, '\A---\n(?<fm>[\s\S]*?)\n---\n')
    if (-not $fm.Success) { continue }
    $head = $fm.Groups['fm'].Value
    $taskBranch = [regex]::Match($head, '(?m)^ブランチ:[ \t]*(\S*)[ \t]*$').Groups[1].Value
    $state = [regex]::Match($head, '(?m)^状態:[ \t]*(\S*)').Groups[1].Value
    if ($taskBranch -ne $Branch -or $state -in @('済み', 'やめた')) { continue }

    $newHead = $head -replace '(?m)^状態:.*$', '状態: 済み'
    if ($newHead -match '(?m)^完了のコミット:') { $newHead = $newHead -replace '(?m)^完了のコミット:.*$', "完了のコミット: $short" }
    else { $newHead += "`n完了のコミット: $short" }
    $out = "---`n$newHead`n---`n" + $text.Substring($fm.Length)
    # 未着手/ と 完了/ は同じ深さなので、本文の相対リンクは書き換えなくてよい
    $null = New-Item -ItemType Directory -Force -Path $doneDir
    $name = $f.Name
    for ($i = 2; Test-Path -LiteralPath (Join-Path $doneDir $name); $i++) { $name = "$($f.BaseName) ($i).md" }
    $dest = Join-Path $doneDir $name
    [System.IO.File]::WriteAllText($dest, $out, $script:Utf8)
    Remove-Item -LiteralPath $f.FullName
    $old = Get-RelPath $work $f.FullName
    $done += Get-RelPath $work $dest
    $paths += $done[-1]
    # -NoCommit で足して未追跡のままのタスクは、移す前のパスが git に無いので渡さない
    if (& git -C $work ls-files -- $old) { $paths += $old }
}
if ($done.Count -eq 0) { return }

# 書き換えたファイルだけをコミットする（work のほかの未コミットの変更は巻き込まない）
$msg = "タスクを済みにした: $Branch のマージ（$short）"
for ($try = 1; ; $try++) {
    # 移す前のパス（削除）と移した先（追加）を両方ステージする
    & git -C $work add -A -- @paths
    if ($LASTEXITCODE -eq 0) { & git -C $work commit -q -m $msg -- @paths }
    if ($LASTEXITCODE -eq 0) { break }
    # ほかのコミットと重なると index.lock で落ちるので、そのときだけ少し待ってやり直す
    if ($try -ge 5 -or -not (Test-Path -LiteralPath (Join-Path $work '.git/index.lock'))) { throw "work へのコミットに失敗した: $($done -join ', ')" }
    Start-Sleep -Seconds 2
}
$done | ForEach-Object { Write-Output "済み: $_（$Branch、$short）" }
