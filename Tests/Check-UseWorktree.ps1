# Tools/Use-Worktree.ps1 を、一時フォルダに作ったリポジトリと origin（ローカルの bare リポジトリ）で動かし、
# origin/main にだけある commit が、切り替えたブランチに入ることを確かめる。
#   - worktree が無く、新しいブランチを作るとき
#   - worktree があり、既にあるブランチに切り替えるとき
#   - worktree が無く、既にあるブランチで作るとき
# ネットワークにも、本物の worktree にも触らない。
# 実行: pwsh -NoProfile -File Tests/Check-UseWorktree.ps1
# 終了コード: 0 = 通った、1 = 食い違いがあった
$ErrorActionPreference = 'Stop'
$script = Join-Path (Split-Path -Parent $PSScriptRoot) 'Tools/Use-Worktree.ps1'
$tmp = Join-Path ([System.IO.Path]::GetTempPath()) ("use-worktree-check-" + [guid]::NewGuid().ToString('N'))
$errors = [System.Collections.Generic.List[string]]::new()

function Invoke-Checked([string]$Dir, [string[]]$GitArgs) {
    $out = & git -C $Dir @GitArgs 2>&1 | ForEach-Object { "$_" }
    if ($LASTEXITCODE -ne 0) { throw "git $($GitArgs -join ' ') が失敗した: $($out -join ' ')" }
    return $out
}
function Set-RepoConfig([string]$Dir) {
    Invoke-Checked $Dir @('config', 'user.name', 'check') | Out-Null
    Invoke-Checked $Dir @('config', 'user.email', 'check@example.invalid') | Out-Null
    Invoke-Checked $Dir @('config', 'core.hooksPath', $hooks) | Out-Null
    Invoke-Checked $Dir @('config', 'core.autocrlf', 'false') | Out-Null
    Invoke-Checked $Dir @('config', 'commit.gpgsign', 'false') | Out-Null
}
# 別の clone から origin の main に commit を足し、その hash を返す（repo の main には入らない）。
function Push-OriginOnly([string]$Name) {
    Invoke-Checked $other @('pull', '-q', '--ff-only', 'origin', 'main') | Out-Null
    Set-Content -LiteralPath (Join-Path $other "$Name.txt") -Value $Name -NoNewline
    Invoke-Checked $other @('add', '-A') | Out-Null
    Invoke-Checked $other @('commit', '-q', '-m', $Name) | Out-Null
    Invoke-Checked $other @('push', '-q', 'origin', 'main') | Out-Null
    return (Invoke-Checked $other @('rev-parse', 'HEAD') | Select-Object -First 1)
}
function Invoke-UseWorktree([int]$Slot, [string]$Branch) {
    $out = & pwsh -NoProfile -File (Join-Path $repo 'Tools/Use-Worktree.ps1') -Slot $Slot -Branch $Branch 2>&1 | ForEach-Object { "$_" }
    if ($LASTEXITCODE -ne 0) { $errors.Add("Use-Worktree -Slot $Slot -Branch $Branch が終了コード $LASTEXITCODE で終わった: $($out -join ' ')") }
}
function Assert-Contains([string]$Commit, [string]$Branch, [string]$Case) {
    & git -C $repo merge-base --is-ancestor $Commit "refs/heads/$Branch" 2>$null
    if ($LASTEXITCODE -ne 0) { $errors.Add("${Case}: origin/main にだけある commit が $Branch に入っていない") }
}

try {
    $null = New-Item -ItemType Directory -Path $tmp
    $hooks = Join-Path $tmp '.nohooks'
    $null = New-Item -ItemType Directory -Path $hooks
    $origin = Join-Path $tmp 'origin.git'
    $repo = Join-Path $tmp 'repo'
    $other = Join-Path $tmp 'other'

    & git init -q --bare -b main $origin
    if ($LASTEXITCODE -ne 0) { throw 'bare リポジトリを作れなかった' }
    & git clone -q $origin $repo 2>$null
    Set-RepoConfig $repo
    Invoke-Checked $repo @('switch', '-q', '-c', 'main') | Out-Null
    $null = New-Item -ItemType Directory -Path (Join-Path $repo 'Tools')
    Copy-Item -LiteralPath $script -Destination (Join-Path $repo 'Tools/Use-Worktree.ps1')
    Invoke-Checked $repo @('add', '-A') | Out-Null
    Invoke-Checked $repo @('commit', '-q', '-m', 'base') | Out-Null
    Invoke-Checked $repo @('push', '-q', 'origin', 'main') | Out-Null
    & git clone -q $origin $other 2>$null
    Set-RepoConfig $other

    # 1. worktree が無く、新しいブランチを作る。
    $x = Push-OriginOnly 'x'
    Invoke-UseWorktree 1 'impl/x'
    Assert-Contains $x 'impl/x' '新しいブランチ'

    # 2. worktree があり、ローカルの main から作った既存のブランチに切り替える。
    Invoke-Checked $repo @('branch', 'impl/y', 'main') | Out-Null
    $y = Push-OriginOnly 'y'
    Invoke-UseWorktree 1 'impl/y'
    Assert-Contains $y 'impl/y' '既存のブランチへの切り替え'

    # 3. worktree が無く、既にあるブランチで作る。
    Invoke-Checked $repo @('branch', 'impl/z', 'main') | Out-Null
    $z = Push-OriginOnly 'z'
    Invoke-UseWorktree 2 'impl/z'
    Assert-Contains $z 'impl/z' '既存のブランチで worktree を作る'
} catch {
    $errors.Add("実行できなかった: $_")
} finally {
    if (Test-Path -LiteralPath $tmp) { Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue }
}

if ($errors.Count -gt 0) {
    $errors | ForEach-Object { Write-Output "FAIL: $_" }
    exit 1
}
Write-Output 'PASS: Use-Worktree.ps1 が origin/main を取り込む'
exit 0
