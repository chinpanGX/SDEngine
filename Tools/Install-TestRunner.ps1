# 定期テストを動かす GitHub Actions の self-hosted runner を、この PC に入れて登録する。
#   引数なし: runner を C:\actions-runner\sdengine に入れ、ラベル sdengine-gpu で登録する。
#             Windows のサービスにはしない。GPU と画面を使うテストは、ログオンした利用者のセッションで動かす必要があるため。
#             代わりに、スタートアップのフォルダに run.cmd を起動する .cmd を置き、ログオンしたときに対話のプロセスとして起動する。
#   -Check:   次の 4 つを確かめ、項目ごとに「OK:」か「FAIL:」の 1 行を出す。FAIL が 1 つでもあれば、終了コード 1。
#             runner   この PC の runner が GitHub で online
#             label    その runner のラベルに sdengine-gpu がある
#             approval fork の PR のワークフローの承認の設定が all_external_contributors
#             task     タスク スケジューラに SDEngine scheduled tests が無い（定期テストが二重に動かないため）
# 登録は、利用者が自分の端末で実行する。登録のトークンは、変数にだけ持ち、画面とログに出さない。
# 実行: pwsh -NoProfile -File Tools/Install-TestRunner.ps1 [-Check] [-Repo <owner/repo>] [-RunnerName <名前>]
# 終了コード: 0 = 成功 / すべて OK、1 = 失敗 / FAIL がある
param(
    [switch]$Check,
    # 既定は、このリポジトリの origin から取る
    [string]$Repo = '',
    [string]$RunnerName = $env:COMPUTERNAME,
    [string]$RunnerDir = 'C:\actions-runner\sdengine'
)
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$OutputEncoding = [System.Text.Encoding]::UTF8

# ワークフローの runs-on と、Run-ScheduledTests.ps1 の登録の名前に合わせる
$label = 'sdengine-gpu'
$taskName = 'SDEngine scheduled tests'
$policy = 'all_external_contributors'
$startupFile = Join-Path ([Environment]::GetFolderPath('Startup')) 'SDEngine test runner.cmd'

if (-not $Repo) {
    $url = "$(git -C (Split-Path -Parent $PSScriptRoot) remote get-url origin)".Trim()
    if ($url -notmatch 'github\.com[:/]([^/]+/[^/]+?)(\.git)?$') { Write-Error "origin から owner/repo を読めない: $url" }
    $Repo = $Matches[1]
}

function Invoke-GhJson([string]$path) {
    $out = @(& gh api $path 2>&1 | ForEach-Object { "$_" })
    if ($LASTEXITCODE -ne 0) { throw "gh api $path が失敗した: $($out -join ' ')" }
    ($out -join "`n") | ConvertFrom-Json
}

if ($Check) {
    $fails = 0
    function Write-Item([string]$item, [bool]$ok, [string]$detail) {
        if ($ok) { Write-Output "OK: $item $detail" } else { Write-Output "FAIL: $item $detail"; $script:fails++ }
    }

    $runner = $null; $runnerError = ''
    try { $runner = @((Invoke-GhJson "repos/$Repo/actions/runners?per_page=100").runners | Where-Object { $_.name -eq $RunnerName })[0] }
    catch { $runnerError = $_.Exception.Message }
    if ($runnerError) {
        Write-Item 'runner' $false $runnerError
        Write-Item 'label' $false $runnerError
    } elseif (-not $runner) {
        Write-Item 'runner' $false "$RunnerName が $Repo に登録されていない"
        Write-Item 'label' $false "$RunnerName が $Repo に登録されていない"
    } else {
        Write-Item 'runner' ($runner.status -eq 'online') "$RunnerName の status は $($runner.status)"
        $names = @($runner.labels | ForEach-Object { $_.name })
        Write-Item 'label' ($names -contains $label) "$RunnerName のラベルは $($names -join ', ')"
    }

    try {
        $actual = (Invoke-GhJson "repos/$Repo/actions/permissions/fork-pr-contributor-approval").approval_policy
        Write-Item 'approval' ($actual -eq $policy) "approval_policy は $actual（要るのは $policy）"
    } catch { Write-Item 'approval' $false $_.Exception.Message }

    # Get-ScheduledTask ではなく schtasks を呼ぶ。テストが PATH の先頭の偽の schtasks に替えられるため
    & schtasks /Query /TN $taskName *> $null
    $taskExists = $LASTEXITCODE -eq 0
    Write-Item 'task' (-not $taskExists) $(if ($taskExists) { "$taskName がある（Run-ScheduledTests.ps1 -Unregister で外す）" } else { "$taskName は無い" })

    exit $(if ($fails -gt 0) { 1 } else { 0 })
}

# 登録。runner の版は固定せず、入れるときの最新の版にする
if (Test-Path -LiteralPath (Join-Path $RunnerDir '.runner')) {
    Write-Output "runner は登録済み: $RunnerDir"
} else {
    $release = Invoke-GhJson 'repos/actions/runner/releases/latest'
    $asset = @($release.assets | Where-Object { $_.name -match '^actions-runner-win-arm64-[\d.]+\.zip$' })[0]
    if (-not $asset) { Write-Error "runner の $($release.tag_name) に Windows Arm64 版が無い" }
    New-Item -ItemType Directory -Force -Path $RunnerDir | Out-Null
    $zip = Join-Path ([System.IO.Path]::GetTempPath()) $asset.name
    Write-Output "取得: $($asset.name)"
    Invoke-WebRequest -Uri $asset.browser_download_url -OutFile $zip
    Expand-Archive -LiteralPath $zip -DestinationPath $RunnerDir -Force
    Remove-Item -LiteralPath $zip -Force

    # --jq で token だけを受ける。応答の全文を出すと、トークンが画面に残るため
    $token = "$(& gh api -X POST "repos/$Repo/actions/runners/registration-token" --jq .token)".Trim()
    if ($LASTEXITCODE -ne 0 -or -not $token) { Write-Error '登録のトークンを取れなかった（gh auth の権限を確かめる）' }
    & (Join-Path $RunnerDir 'config.cmd') --unattended --url "https://github.com/$Repo" --token $token --name $RunnerName --labels $label --work _work
    $code = $LASTEXITCODE
    $token = $null
    if ($code -ne 0) { Write-Error "config.cmd が失敗した（終了コード $code）" }
}

# タスク スケジューラのログオンのトリガーにしない。-Check の task の判定と紛れず、管理者の権限も要らないため
Set-Content -LiteralPath $startupFile -Encoding ascii -Value "@echo off`r`nstart `"SDEngine test runner`" /D `"$RunnerDir`" `"$RunnerDir\run.cmd`"`r`n"
Write-Output "ログオンしたときの起動: $startupFile"
Write-Output "今すぐ起動するときは、$RunnerDir\run.cmd を実行する。確かめるときは、-Check を付けて実行する。"
exit 0
