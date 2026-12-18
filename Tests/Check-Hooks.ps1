# .claude/hooks/ のフック（block-git-push.sh、block-scheduled-tests.sh）に、Claude Code と同じ形の JSON を
# 標準入力で渡し、終了コードを確かめる。
#   - 許す形は 0、止める形は 2 で終わること
# 実行: pwsh -NoProfile -File Tests/Check-Hooks.ps1
# 終了コード: 0 = 通った、1 = 食い違いがあった
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$pushHook = Join-Path $root '.claude/hooks/block-git-push.sh'
$scheduledHook = Join-Path $root '.claude/hooks/block-scheduled-tests.sh'
$errors = [System.Collections.Generic.List[string]]::new()

# Claude Code がフックに使うのは Git の bash。System32 の bash.exe（WSL）を呼ぶと別の環境で動くので避ける。
$bash = $null
$execPath = (& git --exec-path 2>$null)
if ($execPath) {
    $gitRoot = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $execPath))
    $candidate = Join-Path $gitRoot 'bin/bash.exe'
    if (Test-Path -LiteralPath $candidate) { $bash = $candidate }
}
if (-not $bash) {
    $found = Get-Command bash -ErrorAction SilentlyContinue
    if ($found -and $found.Source -notmatch '\\(System32|WindowsApps)\\') { $bash = $found.Source }
}
if (-not $bash) {
    Write-Output 'FAIL: Git の bash.exe が見つからない'
    exit 1
}

$allow = @(
    'git push origin impl/29',
    'git push -u origin fix/x',
    'git push --set-upstream origin impl/29b',
    'git -C C:/w stash push -u -m x',
    'git -C "C:/my dir" push origin impl/29',
    "Set-Location 'C:\Work\SDEngine-impl'; git push origin impl/29",
    'cd /c/Work/SDEngine-impl && git push origin impl/29 2>&1 | tail -5',
    'git push origin main-fix',
    'git push origin impl/29:impl/29',
    'git commit -m "fix"',
    'git status',
    'echo `git rev-parse HEAD`',
    'C:\tools\git.exe -C C:\repo push origin impl/29'
)
$block = @(
    'git push',
    'git push origin',
    'git push origin main',
    'git push origin HEAD:main',
    'git push origin refs/heads/main',
    'git push origin impl/29:main',
    'git push -u origin main',
    'git push origin HEAD',
    'git push -f origin impl/29',
    'git push --force origin impl/29',
    'git push --force-with-lease origin impl/29',
    'git push -uf origin impl/29',
    'git push origin +impl/29',
    'git push --all',
    'git push --mirror origin',
    'git push --tags origin',
    'git push origin --delete x',
    'git push origin :x',
    'git push origin $branch',
    'git push origin ma\in',
    'git push origin ma`in',
    'git pu\sh origin main',
    'git pu`sh origin main',
    'git `push origin main',
    'g\it push origin main',
    'git pu"sh" origin main',
    'g`it push origin main',
    'gi`t push origin main',
    'git $''push'' origin main',
    'git pu$@sh origin main',
    'git $(echo push) origin main',
    '"git" push origin impl/29',
    'git -\C x push origin main',
    'git -`C x push origin main',
    'git -C `x push origin main',
    'git -C C:\repo push origin main',
    "git pu\`nsh origin main",
    'git push origin x:heads/main',
    'git push origin refs/remotes/origin/main',
    'git push origin > out.txt',
    'cd x && git push origin main',
    'git status; git push origin main',
    'git status || git push origin main',
    'git log | git push origin main',
    "git status`ngit push origin main",
    "git push origin \`nmain",
    "git push origin ```nmain",
    "git -C x \`npush origin main",
    'git -C "C:/my dir" push origin main',
    'git -C d push origin main',
    'git -c k=v push origin main',
    '& git push origin main',
    'git commit -m "git push origin fix/x"',
    'bash -c "git push origin impl/29"'
)

# 定期テストは GitHub Actions のワークフローだけが起動する。起動しない参照（一覧、実行の履歴）は止めない。
$scheduledAllow = @(
    'gh workflow list',
    'gh run list --workflow scheduled-tests.yml',
    'gh workflow view scheduled-tests.yml',
    'git log -- .github/workflows/scheduled-tests.yml',
    'pwsh -NoProfile -File Tests/Check-ScheduledTests.ps1'
)
$scheduledBlock = @(
    'gh workflow run scheduled-tests.yml',
    'gh workflow run scheduled-tests',
    'gh workflow run "scheduled-tests.yml"',
    'gh workflow run --ref main scheduled-tests.yml',
    'gh workflow run scheduled-tests.yml --ref main',
    'gh -R owner/SDEngine workflow run scheduled-tests.yml',
    'cd /c/Work/SDEngine && gh workflow run scheduled-tests.yml',
    'pwsh -NoProfile -File Tools/Run-ScheduledTests.ps1',
    'schtasks /run /tn "SDEngine scheduled tests"',
    "Start-ScheduledTask -TaskName 'SDEngine scheduled tests'"
)

function Invoke-Hook([string]$hook, [string]$command) {
    $json = @{ tool_input = @{ command = $command } } | ConvertTo-Json -Compress
    $json | & $bash $hook 2>$null | Out-Null
    return $LASTEXITCODE
}

function Test-HookCases([string]$hook, [string[]]$allowCases, [string[]]$blockCases) {
    $label = Split-Path -Leaf $hook
    foreach ($c in $allowCases) {
        $code = Invoke-Hook $hook $c
        if ($code -ne 0) { $errors.Add("${label}: 許す形が止まった（終了コード $code）: $c") }
    }
    foreach ($c in $blockCases) {
        $code = Invoke-Hook $hook $c
        if ($code -ne 2) { $errors.Add("${label}: 止める形が通った（終了コード $code）: $c") }
    }
}

Test-HookCases $pushHook $allow $block
Test-HookCases $scheduledHook $scheduledAllow $scheduledBlock

# settings.json の deny はフックより先に効くので、許す形に当たる行があると、フックが許しても止まる。
$settings = Get-Content -LiteralPath (Join-Path $root '.claude/settings.json') -Raw -Encoding utf8 | ConvertFrom-Json
foreach ($rule in @($settings.permissions.deny)) {
    if ($rule -notmatch '^(Bash|PowerShell)\((.*)\)$') { continue }
    $pattern = '^' + ([regex]::Escape($Matches[2]) -replace '\\\*', '.*') + '$'
    foreach ($c in $allow) {
        if ($c -match $pattern) { $errors.Add("settings.json の deny「$rule」が許す形に当たる: $c") }
    }
}

if ($errors.Count -gt 0) {
    $errors | ForEach-Object { Write-Output "FAIL: $_" }
    exit 1
}
Write-Output "PASS: フックの判定（push: 許す $($allow.Count) 件、止める $($block.Count) 件。定期テスト: 許す $($scheduledAllow.Count) 件、止める $($scheduledBlock.Count) 件）"
exit 0
