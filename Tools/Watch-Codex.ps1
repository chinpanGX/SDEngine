# Codex のセッションの記録を、ターミナルで読みやすく追う。
# 使い方: pwsh -NoProfile -File Tools\Watch-Codex.ps1 -WorkTree C:\Work\SDEngine-impl
# その worktree で、いちばん新しく書かれたセッションを追い、新しいセッションが始まったら乗り換える。
# 見るだけで、動いている作業には触らない。herdr のペインで動かすと、worktree ごとに並べて見られる。
param([string]$WorkTree = 'C:\Work\SDEngine-impl', [int]$Tail = 15)

$OutputEncoding = [Console]::OutputEncoding = [Text.Encoding]::UTF8
$root = "$HOME\.codex\sessions"
$cwdCache = @{}

function Get-SessionCwd($f) {
    if (-not $cwdCache.ContainsKey($f.FullName)) {
        try { $cwdCache[$f.FullName] = (Get-Content -LiteralPath $f.FullName -TotalCount 1 -Encoding UTF8 | ConvertFrom-Json).payload.cwd }
        catch { return $null }
    }
    $cwdCache[$f.FullName]
}

function Find-Latest {
    Get-ChildItem $root -Recurse -Filter *.jsonl | Sort-Object LastWriteTime -Descending | Select-Object -First 20 |
        Where-Object { (Get-SessionCwd $_) -eq $WorkTree } | Select-Object -First 1
}

function Show-Line([string]$line) {
    try { $o = $line | ConvertFrom-Json } catch { return }
    $p = $o.payload
    $t = try { ([datetime]$o.timestamp).ToLocalTime().ToString('HH:mm:ss') } catch { '' }
    switch ($p.type) {
        'custom_tool_call' {
            $cmd = if ($p.input -match 'cmd:\s*[`"](.+?)[`"]\s*,') { $Matches[1] } else { $p.input }
            $cmd = ($cmd -replace '\\n', ' ' -replace '\s+', ' ')
            if ($cmd.Length -gt 160) { $cmd = $cmd.Substring(0, 160) + '…' }
            Write-Host "$t [実行] $cmd" -ForegroundColor Yellow
        }
        'function_call' { Write-Host "$t [実行] $($p.name) $($p.arguments)" -ForegroundColor Yellow }
        'message' {
            $text = ($p.content | ForEach-Object { $_.text }) -join ' '
            if ($p.role -eq 'assistant' -and $text) { Write-Host "$t [Codex] $text" -ForegroundColor Green }
        }
        'task_complete' { Write-Host "$t ===== 作業が終わった =====" -ForegroundColor Magenta }
    }
}

Write-Host "== $WorkTree の Codex を待っている" -ForegroundColor Cyan
$current = $null; $pos = 0
while ($true) {
    $latest = Find-Latest
    if ($latest -and $latest.FullName -ne $current) {
        $current = $latest.FullName
        Write-Host "`n== $($latest.Name)" -ForegroundColor Cyan
        $lines = @(Get-Content -LiteralPath $current -Encoding UTF8)
        $lines | Select-Object -Last $Tail | ForEach-Object { Show-Line $_ }
        $pos = $lines.Count
    } elseif ($current) {
        $lines = @(Get-Content -LiteralPath $current -Encoding UTF8)
        if ($lines.Count -gt $pos) { $lines[$pos..($lines.Count - 1)] | ForEach-Object { Show-Line $_ }; $pos = $lines.Count }
    }
    Start-Sleep -Seconds 2
}
