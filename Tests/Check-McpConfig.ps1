# リポジトリの根の .mcp.json と、MCP サーバーの使う人向けの文書を確かめる。
#   - .mcp.json が JSON として読め、mcpServers.sdengine の command が Build/bin/Debug/Editor.Mcp.exe、args が ["--project", "Samples/Demo"]
#   - docs/MCPサーバー.md があり、docs/README.md からリンクされている
# 実行: pwsh -NoProfile -File Tests/Check-McpConfig.ps1
# 終了コード: 0 = 通った、1 = 食い違いがあった
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$errors = [System.Collections.Generic.List[string]]::new()

$configPath = Join-Path $root '.mcp.json'
if (-not (Test-Path -LiteralPath $configPath)) {
    $errors.Add('.mcp.json が無い')
} else {
    $config = $null
    try { $config = Get-Content -LiteralPath $configPath -Raw -Encoding utf8 | ConvertFrom-Json }
    catch { $errors.Add(".mcp.json が JSON として読めない: $($_.Exception.Message)") }
    if ($null -ne $config) {
        $server = $config.mcpServers.sdengine
        if ($null -eq $server) {
            $errors.Add('.mcp.json に mcpServers.sdengine が無い')
        } else {
            if ($server.command -cne 'Build/bin/Debug/Editor.Mcp.exe') {
                $errors.Add("mcpServers.sdengine.command が Build/bin/Debug/Editor.Mcp.exe でない: $($server.command)")
            }
            $actualArgs = @($server.args)
            if ($actualArgs.Count -ne 2 -or $actualArgs[0] -cne '--project' -or $actualArgs[1] -cne 'Samples/Demo') {
                $errors.Add("mcpServers.sdengine.args が [""--project"", ""Samples/Demo""] でない: $($actualArgs -join ', ')")
            }
        }
    }
}

if (-not (Test-Path -LiteralPath (Join-Path $root 'docs/MCPサーバー.md'))) {
    $errors.Add('docs/MCPサーバー.md が無い')
}
$readme = Join-Path $root 'docs/README.md'
if (-not (Test-Path -LiteralPath $readme) -or
    -not (Get-Content -LiteralPath $readme -Raw -Encoding utf8).Contains('](MCPサーバー.md)')) {
    $errors.Add('docs/README.md から MCPサーバー.md へのリンクが無い')
}

if ($errors.Count -gt 0) {
    $errors | ForEach-Object { Write-Output "FAIL: $_" }
    exit 1
}
Write-Output 'OK: .mcp.json が sdengine の MCP サーバーを登録し、docs/MCPサーバー.md が docs/README.md からリンクされている'
exit 0
