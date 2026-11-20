# docs の変更履歴を git log から出す（log.md は作らない）。読み取りだけ。
# 実行: pwsh -NoProfile -File docs/tools/Get-DocsLog.ps1 [-Count 20] [-Path docs/仕様書] [-Since 2026-11-01] [-Grep 語] [-Files] [-Body]
#   -Path : 対象のパス（リポジトリのルートからの相対。既定は docs）
#   -Files: 変更したファイルも出す
#   -Body : コミットメッセージの本文も出す

param(
    [int]$Count = 20,
    [string]$Path = 'docs',
    [string]$Since,
    [string]$Grep,
    [switch]$Files,
    [switch]$Body
)
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)

$repo = (& git -C $PSScriptRoot rev-parse --show-toplevel).Trim()
$format = if ($Body) { '%h %ad %s%n%b' } else { '%h %ad %s' }
$args = @('-C', $repo, '-c', 'core.quotepath=false', 'log', '-n', $Count, '--date=short', "--pretty=format:$format")
if ($Since) { $args += "--since=$Since" }
if ($Grep) { $args += "--grep=$Grep" }
if ($Files) { $args += '--name-status' }
$args += @('--', $Path)
& git @args
