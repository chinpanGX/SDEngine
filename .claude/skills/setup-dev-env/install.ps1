# SDEngine 開発環境の導入。-Execute を付けない限り、実行する内容を表示するだけ（ドライラン）。
# 実行: pwsh -NoProfile -File install.ps1 -Item msvc [-Execute]
# 終了コード: 0 = 成功またはドライラン、1 = 失敗、2 = 管理者権限が必要で実行していない。

param(
    [Parameter(Mandatory)][ValidateSet('msvc', 'vs-dotnet', 'rules-link', 'rider', 'pix', 'graphics-tools')][string]$Item,
    [switch]$Execute
)

$ErrorActionPreference = 'Stop'
$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)

# 項目ごとの定義: 実行する行（人間にそのまま渡せる 1 行）、管理者権限が要るか
$wingetCommon = '--exact --accept-package-agreements --accept-source-agreements'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
$plans = @{
    'rules-link' = @{
        Admin = $false
        Description = '.claude/rules を docs/rules へのジャンクションにする（ルールの実体は docs/rules。管理者権限は不要。git は追跡しない）'
        Line = "New-Item -ItemType Junction -Path `"$repoRoot\.claude\rules`" -Target `"$repoRoot\docs\rules`""
    }
    'msvc' = @{
        Admin = $true
        Description = 'Visual Studio Build Tools 2026 と「C++ によるデスクトップ開発」ワークロード（Windows SDK を含む）'
        Line = "winget install --id Microsoft.VisualStudio.BuildTools $wingetCommon --override `"--passive --wait --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended`""
    }
    'vs-dotnet' = @{
        Admin = $true
        Description = 'Visual Studio の「.NET デスクトップ開発」ワークロード（WPF。Editor を Visual Studio で開き、msbuild で C# をビルドするのに要る）'
        Line = "& `"`${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\setup.exe`" modify --installPath `"`$(& `"`${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe`" -latest -products * -property installationPath)`" --add Microsoft.VisualStudio.Workload.ManagedDesktop --passive --norestart"
    }
    'graphics-tools' = @{
        Admin = $true
        Description = 'Windows の機能 Graphics Tools（D3D12 Debug Layer）'
        Line = 'Add-WindowsCapability -Online -Name Tools.Graphics.DirectX~~~~0.0.1.0'
    }
    'rider' = @{
        Admin = $false
        Description = 'JetBrains Rider の最新版（2026.1 以上が必要。サインインは人間の操作）'
        Line = "winget install --id JetBrains.Rider $wingetCommon"
    }
    'pix' = @{
        Admin = $false
        Description = 'Microsoft PIX（任意。実装を始める前）'
        Line = "winget install --id Microsoft.PIX $wingetCommon"
    }
}

$plan = $plans[$Item]
Write-Output "対象: $Item"
Write-Output "内容: $($plan.Description)"
Write-Output "実行する行: $($plan.Line)"
Write-Output "管理者権限: $(if ($plan.Admin) { '必要' } else { '不要' })（今のシェル: $(if ($isAdmin) { '管理者' } else { '一般' })）"

if (-not $Execute) {
    Write-Output 'ドライラン。実行するには -Execute を付ける。'
    exit 0
}

if ($plan.Admin -and -not $isAdmin) {
    Write-Output ''
    Write-Output '管理者権限が無いので実行しない。管理者の PowerShell を開き、次の 1 行を実行してください:'
    Write-Output $plan.Line
    Write-Output '終わったら check.ps1 をもう一度実行する。'
    exit 2
}

Write-Output '実行する...'
try {
    Invoke-Expression $plan.Line
    if ($LASTEXITCODE -ne 0 -and $null -ne $LASTEXITCODE) { throw "終了コード $LASTEXITCODE" }
} catch {
    Write-Output "失敗: $($_.Exception.Message)"
    exit 1
}
Write-Output '完了。check.ps1 で確認する。'
exit 0
