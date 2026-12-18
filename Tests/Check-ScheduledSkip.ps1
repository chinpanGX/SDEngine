# 定期テストのスクリプトを、一時フォルダに作ったリポジトリと origin（ローカルの bare リポジトリ）で動かし、
# テストする commit を origin/main で決めることを確かめる。
#   1. origin/main が前の回にテストした commit から進んでいなければ、SCHEDULED SKIP と終了コード 0
#      （ローカルの main が origin/main より遅れていても、fetch した origin/main で判定する）
#   2. 進んだら、-DryRun でテストする origin/main の commit を出し、worktree を作る前に終わる
# 写したスクリプトだけを動かす。本物の SDEngine-scheduled にも、ネットワークにも触らない。
# 実行: pwsh -NoProfile -File Tests/Check-ScheduledSkip.ps1
# 終了コード: 0 = 通った、1 = 食い違いがあった
$ErrorActionPreference = 'Stop'
$name = 'Run-ScheduledTests.ps1'
$script = Join-Path (Split-Path -Parent $PSScriptRoot) "Tools/$name"
$tmp = Join-Path ([System.IO.Path]::GetTempPath()) ("scheduled-skip-check-" + [guid]::NewGuid().ToString('N'))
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
function Invoke-Scheduled([string[]]$ScriptArgs) {
    $out = @(& pwsh -NoProfile -File (Join-Path $repo "Tools/$name") @ScriptArgs 2>&1 | ForEach-Object { "$_" })
    return [pscustomobject]@{ Code = $LASTEXITCODE; Text = ($out -join "`n") }
}

try {
    $null = New-Item -ItemType Directory -Path $tmp
    $hooks = Join-Path $tmp '.nohooks'
    $null = New-Item -ItemType Directory -Path $hooks
    $origin = Join-Path $tmp 'origin.git'
    $repo = Join-Path $tmp 'repo'
    $other = Join-Path $tmp 'other'
    # スクリプトは、repo の隣の SDEngine-scheduled を worktree にする。
    $wt = Join-Path $tmp 'SDEngine-scheduled'

    & git init -q --bare -b main $origin
    if ($LASTEXITCODE -ne 0) { throw 'bare リポジトリを作れなかった' }
    & git clone -q $origin $repo 2>$null
    Set-RepoConfig $repo
    Invoke-Checked $repo @('switch', '-q', '-c', 'main') | Out-Null
    $null = New-Item -ItemType Directory -Path (Join-Path $repo 'Tools')
    Copy-Item -LiteralPath $script -Destination (Join-Path $repo "Tools/$name")
    Invoke-Checked $repo @('add', '-A') | Out-Null
    Invoke-Checked $repo @('commit', '-q', '-m', 'base') | Out-Null
    Invoke-Checked $repo @('push', '-q', 'origin', 'main') | Out-Null
    & git clone -q $origin $other 2>$null
    Set-RepoConfig $other

    # 1. origin/main の commit を前の回の commit にする。ローカルの main は遅れたまま。
    $x = Push-OriginOnly 'x'
    $lastDir = Join-Path $wt 'Build'
    $null = New-Item -ItemType Directory -Path $lastDir
    Set-Content -LiteralPath (Join-Path $lastDir 'scheduled-last.txt') -Value $x -NoNewline
    $r = Invoke-Scheduled @()
    if ($r.Code -ne 0) { $errors.Add("進んでいないとき: 終了コードが $($r.Code)（0 のはず）: $($r.Text)") }
    if ($r.Text -notmatch 'SCHEDULED SKIP') { $errors.Add("進んでいないとき: SCHEDULED SKIP が出ていない: $($r.Text)") }
    if (Test-Path -LiteralPath (Join-Path $wt '.git')) { $errors.Add('進んでいないとき: worktree が作られた') }

    # 2. origin/main が進んだ。-DryRun でテストする commit を出し、worktree を作らない。
    $y = Push-OriginOnly 'y'
    $r = Invoke-Scheduled @('-DryRun')
    if ($r.Code -ne 0) { $errors.Add("進んだとき: 終了コードが $($r.Code)（0 のはず）: $($r.Text)") }
    if ($r.Text -notmatch [regex]::Escape($y)) { $errors.Add("進んだとき: origin/main の commit $y が出ていない: $($r.Text)") }
    if ($r.Text -match 'SCHEDULED SKIP') { $errors.Add("進んだとき: SKIP になった: $($r.Text)") }
    if (Test-Path -LiteralPath (Join-Path $wt '.git')) { $errors.Add('進んだとき: -DryRun なのに worktree が作られた') }
} catch {
    $errors.Add("実行できなかった: $_")
} finally {
    if (Test-Path -LiteralPath $tmp) { Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue }
}

if ($errors.Count -gt 0) {
    $errors | ForEach-Object { Write-Output "FAIL: $_" }
    exit 1
}
Write-Output 'PASS: 定期テストが origin/main で SKIP とテストする commit を決める'
exit 0
