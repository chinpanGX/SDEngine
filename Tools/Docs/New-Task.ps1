# タスク（work/タスク/未着手/。あとでやることを 1 つ 1 ファイルで控える）を足し、work リポジトリにすぐコミットする。
# 済んだタスクは Complete-MergedTasks.ps1 が work/タスク/完了/ に移す。
# 実行: pwsh -NoProfile -File Tools/Docs/New-Task.ps1 -Title <タスク名> [-Source <出どころ>] [-Branch <作るブランチ>] [-Requires <先に要るもの>] [-Ids <関係する ID>] [-Note <補足>] [-NoCommit]
#   -Branch: このブランチが main にマージされると、フック（Complete-MergedTasks.ps1）が「済み」にする。あとから書き足してもよい
#   -NoCommit: 書くだけでコミットしない（まとめて足すとき）
# 同じタスク名の、済んでいないタスクがあれば、何も書かずに終わる。書いたファイルの work/ からのパスを出す。
param(
    [Parameter(Mandatory = $true)][string]$Title,
    [string]$Source = '',
    [string]$Branch = '',
    [string]$Requires = '',
    [string]$Ids = '',
    [string]$Note = '',
    [switch]$NoCommit
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'DocsLib.ps1')

$work = Get-WorkRoot
$taskDir = Join-Path $work 'タスク/未着手'
$null = New-Item -ItemType Directory -Force -Path $taskDir
$Title = $Title.Trim()

foreach ($f in (Get-ChildItem -LiteralPath $taskDir -File -Filter *.md)) {
    $text = [System.IO.File]::ReadAllText($f.FullName, $script:Utf8)
    $state = [regex]::Match($text, '(?m)^状態:[ \t]*(\S*)').Groups[1].Value
    if ($text.Contains("`n# $Title`n") -and $state -notin @('済み', 'やめた')) {
        Write-Output "既にある: タスク/未着手/$($f.Name)"
        return
    }
}

# ファイル名はタスク名から作る。使えない文字を除き、長い名前は 60 文字で切る。同じ名前があれば番号を付ける
$base = (($Title -replace '`', '') -replace '[\\/:*?"<>|#\[\]]', '_' -replace '\s+', ' ').Trim()
if ($base.Length -gt 60) { $base = $base.Substring(0, 60).Trim() }
$name = "$base.md"
for ($i = 2; Test-Path -LiteralPath (Join-Path $taskDir $name); $i++) { $name = "$base ($i).md" }
$file = Join-Path $taskDir $name

$body = @(
    '---'
    '状態: 未着手'
    "ブランチ: $Branch".TrimEnd()
    '完了のコミット:'
    '---'
    ''
    "# $Title"
    ''
    "- 出どころ: $Source".TrimEnd()
    "- 先に要るもの: $Requires".TrimEnd()
    "- 関係する ID: $Ids".TrimEnd()
    ''
) + $(if ($Note) { @($Note, '') } else { @() })
[System.IO.File]::WriteAllText($file, ($body -join "`n"), $script:Utf8)

$rel = Get-RelPath $work $file
if (-not $NoCommit) {
    for ($try = 1; ; $try++) {
        & git -C $work add -- $rel
        if ($LASTEXITCODE -eq 0) { & git -C $work commit -q -m "タスクを足した: $Title" -- $rel }
        if ($LASTEXITCODE -eq 0) { break }
        # ほかのコミットと重なると index.lock で落ちるので、そのときだけ少し待ってやり直す
        if ($try -ge 5 -or -not (Test-Path -LiteralPath (Join-Path $work '.git/index.lock'))) { throw "work へのコミットに失敗した: $rel" }
        Start-Sleep -Seconds 2
    }
}
Write-Output $rel
