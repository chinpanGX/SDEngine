# まとまりのブランチの変更を、Claude Security のプラグインのシェル版でスキャンする。
# 見つかったものは、1 つずつ work/タスク/未着手/ のタスクにする（New-Task.ps1）。
# 実行: pwsh -NoProfile -File Tools/Invoke-SecurityScan.ps1 -WorkTree <worktree> [-Base origin/main] [-Effort low|medium|high] [-DryRun]
#
# 手順:
#   1. まとまりの差分（<Base>...HEAD）のファイルのうち、攻撃を受けうる場所（-Surface）に入るものを探す。
#      1 つも無ければ、スキャンしない（SKIP）。トークンを使わないため。
#   2. 当たった場所だけを --scope にして、シェル版（scripts\cli.py）を動かす。
#      --yes は、利用者が決めた「run-plan のスキャンは時間とトークンを毎回了承する」に基づいて付ける。
#      Windows ではプラグインのサンドボックスが使えないので、--no-sandbox で動かす。
#      このとき、スキャンの Claude Code は、利用者の権限と auto モードで動く。
#   3. 報告の SARIF を読み、level が note でない結果（変更より古い問題でないもの）をタスクにする。
#
# スキャンは数分から数十分かかる。進める役は、バックグラウンドで動かす。
# 出力: 途中の行と、最後の行 SECURITY_SCAN <語>。
#   SECURITY_SCAN SKIP <理由>
#   SECURITY_SCAN DONE findings=<数> tasks=<数> report=<報告のフォルダ>
#   SECURITY_SCAN FAIL <理由>       スキャンが終わらなかった（終了コード 1）
#   SECURITY_SCAN BAD_START <理由>  始められなかった（終了コード 2）
param(
    [Parameter(Mandatory = $true)][string]$WorkTree,
    [string]$Base = 'origin/main',
    [ValidateSet('low', 'medium', 'high')][string]$Effort = 'medium',
    # 攻撃を受けうる場所。外から来るファイル、通信、AI の道具からの引数、ファイルの書き出し、HTML の消毒を扱う所
    [string[]]$Surface = @(
        'Runtime/Asset',
        'Runtime/EditorLink',
        'Editor/Editor.Core/Protocol',
        'Editor/Editor.Mcp',
        'Editor/Editor.Cli',
        'Tools/MarkdownViewer'
    ),
    [string]$PluginDir = '',
    # スキャンせずに、動かすコマンドを出すだけにする
    [switch]$DryRun
)
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8

function Stop-Scan([string]$Word, [string]$Reason, [int]$Code) {
    Write-Output "SECURITY_SCAN $Word $Reason"
    exit $Code
}

if (-not (Test-Path -LiteralPath (Join-Path $WorkTree '.git'))) { Stop-Scan 'BAD_START' "worktree が無い: $WorkTree" 2 }
$WorkTree = (Resolve-Path -LiteralPath $WorkTree).Path

# 1. 差分のうち、攻撃を受けうる場所に入るもの
$changed = @(& git -C $WorkTree diff --name-only "$Base...HEAD")
if ($LASTEXITCODE -ne 0) { Stop-Scan 'BAD_START' "差分を取れない: $Base...HEAD" 2 }
$scope = @($Surface | Where-Object { $s = $_; $changed | Where-Object { $_.StartsWith("$s/") } } | Select-Object -Unique)
if ($scope.Count -eq 0) { Stop-Scan 'SKIP' "攻撃を受けうる場所に触る変更が無い（変えたファイル $($changed.Count) 個）" 0 }
Write-Output "scope: $($scope -join ',')"

# 2. プラグインの場所。更新で変わるので、毎回インストールの記録から探す
if (-not $PluginDir) {
    $installed = Join-Path $HOME '.claude/plugins/installed_plugins.json'
    if (Test-Path -LiteralPath $installed) {
        $entry = (Get-Content -LiteralPath $installed -Raw -Encoding utf8 | ConvertFrom-Json).plugins.'claude-security@claude-plugins-official'
        if ($entry) { $PluginDir = @($entry)[0].installPath }
    }
}
$cli = if ($PluginDir) { Join-Path $PluginDir 'scripts/cli.py' } else { '' }
if (-not $cli -or -not (Test-Path -LiteralPath $cli)) { Stop-Scan 'BAD_START' 'claude-security のプラグインが無い（claude plugin install claude-security@claude-plugins-official）' 2 }

$output = Join-Path $WorkTree 'Build/security'
$null = New-Item -ItemType Directory -Force -Path $output
$scanArgs = @('-IS', $cli, $WorkTree, '--no-sandbox', '--base', $Base, '--scope', ($scope -join ','), '--effort', $Effort, '--yes', '--output', $output)
Write-Output "command: python $($scanArgs -join ' ')"
if ($DryRun) { Stop-Scan 'SKIP' '-DryRun なのでスキャンしない' 0 }

# スキャンは長い。その間にまとまりがマージされて枝が消えると、worktree は枝の無い状態になる。そのため、名前は先に控える。
$branch = "$(& git -C $WorkTree branch --show-current)".Trim()
if (-not $branch) { $branch = "$(& git -C $WorkTree rev-parse --short HEAD)".Trim() }
$before = @(Get-ChildItem -LiteralPath $output -Directory -Filter 'CLAUDE-SECURITY-*' | ForEach-Object FullName)
& python @scanArgs
$code = $LASTEXITCODE
$report = Get-ChildItem -LiteralPath $output -Directory -Filter 'CLAUDE-SECURITY-*' |
    Where-Object { $_.FullName -notin $before } | Sort-Object LastWriteTime | Select-Object -Last 1
if ($code -eq 2) { Stop-Scan 'BAD_START' 'シェル版が始められなかった（上の出力を見る）' 2 }
if ($code -ne 0 -or -not $report) { Stop-Scan 'FAIL' "シェル版の終了コード $code、報告 $(if ($report) { $report.FullName } else { 'なし' })" 1 }

# 3. 報告の SARIF から、タスクを作る
$sarif = Get-ChildItem -LiteralPath $report.FullName -Recurse -File -Filter '*.sarif' | Select-Object -First 1
if (-not $sarif) { Stop-Scan 'FAIL' "報告に SARIF が無い: $($report.FullName)" 1 }
$results = @((Get-Content -LiteralPath $sarif.FullName -Raw -Encoding utf8 | ConvertFrom-Json).runs | ForEach-Object { $_.results } | Where-Object { $_ })
$newTask = Join-Path $PSScriptRoot 'Docs/New-Task.ps1'
$tasks = 0
foreach ($r in $results) {
    if ($r.level -eq 'note') { continue }
    $loc = @($r.locations)[0].physicalLocation
    $file = if ($loc) { $loc.artifactLocation.uri } else { '(場所なし)' }
    $line = if ($loc -and $loc.region) { $loc.region.startLine } else { 0 }
    $text = ($r.message.text -replace '\s+', ' ').Trim()
    if ($text.Length -gt 400) { $text = $text.Substring(0, 400) + '…' }
    $title = "脆弱性を直す: $([System.IO.Path]::GetFileName($file)):$line $($r.ruleId)"
    & pwsh -NoProfile -File $newTask -Title $title -Source "Claude Security（$branch）" `
        -Note "$file`:$line、$($r.ruleId)、$($r.level)。$text 報告: $($report.FullName)" | Out-Null
    $tasks++
}
Write-Output "SECURITY_SCAN DONE findings=$($results.Count) tasks=$tasks report=$($report.FullName)"
exit 0
