# エディタを、ほかの PC で動かせる一式（フォルダと zip）にまとめる。
# Release、Arm64 でビルドし、Build/bin/Release から Build/dist/SDEngine-Editor-<コミットの短いハッシュ>/ に写して、同じ名前の zip を作る。
# アセットは含めない（配るのはエディタだけで、プロジェクトは使う人が持つため）。ProtocolGen（リポジトリの中で使う道具）と .exp も含めない。
# Editor.Cli と Editor.Mcp（AI のエージェントがエディタを操作する道具）は入れる。Editor.exe はこの 2 つを参照しないので、別にビルドする。
# Hub（プロジェクトを作り、選んで開くアプリ）も入れる。Editor.exe は Hub を参照しないので、別にビルドする。
# 外部のライブラリのライセンスのまとめを入れる。ThirdPartyNotices.Editor.txt は一式の全部、ThirdPartyNotices.txt は書き出したゲームに入る分（Tools/New-ThirdPartyNotices.ps1）。
# .lib は、スクリプトのリンクに使う SDEngine.lib だけを入れる。スクリプトが include するエンジンのヘッダ（Runtime の下の .h）は、構成のまま include/ に入れる。
# x64 の dll が混ざると Arm64 の PC で起動に失敗するので、ネイティブの exe と dll がすべて ARM64 であることを確かめ、違えば一式を作らずに失敗する。
# -Platform x64 なら、Build/x64/bin/Release から SDEngine-Editor-<コミットの短いハッシュ>-x64/ を作り、すべて x64 であることを確かめる（Arm64 の一式の名前は変えない）。
# 実行: pwsh -NoProfile -File Tools/New-EditorPackage.ps1 [-WorkTree <フォルダ>] [-OutDir <フォルダ>] [-Platform ARM64|x64] [-NoBuild] [-NoSmoke]
#   -WorkTree: ビルドして写す元のリポジトリ（省くとこのスクリプトのあるリポジトリ）
#   -OutDir: 一式を置くフォルダ（省くと <WorkTree>/Build/dist）
#   -NoBuild: ビルドせず、今ある Build/bin/Release を写す
#   -NoSmoke: 一式のフォルダから Runtime.exe、Editor.exe、Hub.exe、Editor.Mcp.exe、Editor.Cli.exe を起動して確かめるのを省く
# 終了コード: 0 = 作った、1 = 作れなかった（ビルドの失敗、ARM64 でないファイル、起動の確認の失敗）
param([string]$WorkTree, [string]$OutDir, [ValidateSet('ARM64', 'x64')][string]$Platform = 'ARM64', [switch]$NoBuild, [switch]$NoSmoke)

$ErrorActionPreference = 'Stop'
if (-not $WorkTree) { $WorkTree = Split-Path -Parent $PSScriptRoot }
$WorkTree = (Resolve-Path -LiteralPath $WorkTree).Path
if (-not $OutDir) { $OutDir = Join-Path $WorkTree 'Build\dist' }
$isX64 = $Platform -eq 'x64'
$buildRoot = Join-Path $WorkTree ($isX64 ? 'Build\x64' : 'Build')
$bin = Join-Path $buildRoot 'bin\Release'
# インポート ライブラリは、bin でなく lib/<構成> に出る
$sdEngineLib = Join-Path $buildRoot 'lib\Release\SDEngine.lib'
# 一式に入れてよいネイティブのファイルの CPU（PE の Machine）
$machine = $isX64 ? '8664' : 'AA64'

function Stop-Package([string]$Message) { Write-Output "FAIL: $Message"; exit 1 }

# PE の見出しから、ネイティブのファイルの CPU を返す。.NET のファイル（CLR の見出しがある）は CPU を問わないので $null を返す。
function Get-NativeMachine([string]$Path) {
    $b = [System.IO.File]::ReadAllBytes($Path)
    if ($b.Length -lt 0x40 -or $b[0] -ne 0x4D -or $b[1] -ne 0x5A) { return 'not PE' }
    $pe = [BitConverter]::ToInt32($b, 0x3C)
    if ($pe -lt 0 -or $pe + 24 -gt $b.Length) { return 'not PE' }
    $machine = [BitConverter]::ToUInt16($b, $pe + 4)
    $opt = $pe + 24
    $dirs = $opt + $(if ([BitConverter]::ToUInt16($b, $opt) -eq 0x20b) { 112 } else { 96 })
    if ($dirs + 15 * 8 -le $b.Length -and [BitConverter]::ToUInt32($b, $dirs + 14 * 8) -ne 0) { return $null }
    '{0:X4}' -f $machine
}

$hash = (& git -C $WorkTree rev-parse --short HEAD).Trim()
if ($LASTEXITCODE -ne 0 -or -not $hash) { Stop-Package "コミットのハッシュを取れない: $WorkTree" }
$name = "SDEngine-Editor-$hash" + ($isX64 ? '-x64' : '')

if (-not $NoBuild) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.ARM64 -property installationPath | Select-Object -First 1
    if (-not $vs) { Stop-Package 'Arm64 の C++ のツールがある Visual Studio が見つからない' }
    $vcvars = Join-Path $vs ('VC\Auxiliary\Build\' + ($isX64 ? 'vcvarsarm64_amd64.bat' : 'vcvarsarm64.bat'))
    $runtime = Join-Path $WorkTree 'Runtime\Runtime\Runtime.vcxproj'
    $editor = Join-Path $WorkTree 'Editor\Editor\Editor.csproj'
    $hub = Join-Path $WorkTree 'Editor\Hub\Hub.csproj'
    # Editor.Cli は Editor.Mcp の参照で一緒に出る
    $mcp = Join-Path $WorkTree 'Editor\Editor.Mcp\Editor.Mcp.csproj'
    $dotnetPlatform = $isX64 ? '-p:Platform=x64' : ''
    $out = & cmd /d /c "call `"$vcvars`" >nul && msbuild `"$runtime`" -restore -p:RestorePackagesConfig=true -p:Configuration=Release -p:Platform=$Platform -m -v:m -nologo && dotnet build `"$editor`" -c Release $dotnetPlatform -nologo -v:m && dotnet build `"$hub`" -c Release $dotnetPlatform -nologo -v:m && dotnet build `"$mcp`" -c Release $dotnetPlatform -nologo -v:m" 2>&1 | ForEach-Object { "$_" }
    if ($LASTEXITCODE -ne 0) {
        $out | Where-Object { $_ -match 'error' } | Select-Object -First 20 | ForEach-Object { Write-Output $_ }
        Stop-Package 'Release のビルドに失敗した'
    }
}
$missing = @('Editor.exe', 'Runtime.exe', 'Hub.exe' | Where-Object { -not (Test-Path -LiteralPath (Join-Path $bin $_)) })
if ($missing.Count -gt 0) { Stop-Package "$($missing -join '、') が無い: $bin" }

# 写す前に調べる（対象の CPU でないものがあれば、一式を作らない）
$exclude = '^ProtocolGen\.|\.(exp|lib)$'
$files = @(Get-ChildItem -LiteralPath $bin -Recurse -File | Where-Object { $_.Name -notmatch $exclude })
$bad = @(foreach ($f in $files | Where-Object Extension -in '.exe', '.dll') {
    $m = Get-NativeMachine $f.FullName
    if ($null -ne $m -and $m -ne $machine) { "$([System.IO.Path]::GetRelativePath($bin, $f.FullName)) ($m)" }
})
if ($bad.Count -gt 0) {
    $bad | ForEach-Object { Write-Output "  $Platform でない: $_" }
    Stop-Package "$Platform でないネイティブのファイルが $($bad.Count) 個ある"
}

$runtimeDir = Join-Path $WorkTree 'Runtime'
$headers = @(if (Test-Path -LiteralPath $runtimeDir) { Get-ChildItem -LiteralPath $runtimeDir -Recurse -File -Filter '*.h' })
if ($headers.Count -eq 0) { Stop-Package "エンジンのヘッダが無い: $runtimeDir" }
# 一式のエディタがスクリプトをリンクできないものを配らない
if (-not (Test-Path -LiteralPath $sdEngineLib)) { Stop-Package "SDEngine.lib が無い: $sdEngineLib" }

$null = New-Item -ItemType Directory -Force -Path $OutDir
$dest = Join-Path $OutDir $name
$zip = "$dest.zip"
foreach ($p in $dest, $zip) { if (Test-Path -LiteralPath $p) { Remove-Item -LiteralPath $p -Recurse -Force } }
foreach ($f in $files) {
    $to = Join-Path $dest ([System.IO.Path]::GetRelativePath($bin, $f.FullName))
    $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $to)
    Copy-Item -LiteralPath $f.FullName -Destination $to
}
Copy-Item -LiteralPath $sdEngineLib -Destination $dest
# 開発のツリーでスクリプトに渡す include の根（Runtime）と同じ構成にし、include の書き方を一式でも変えずに済ませる
foreach ($h in $headers) {
    $to = Join-Path $dest (Join-Path 'include' ([System.IO.Path]::GetRelativePath($runtimeDir, $h.FullName)))
    $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $to)
    Copy-Item -LiteralPath $h.FullName -Destination $to
}

# 外部のライブラリのライセンスは、配るときに表示を求める。ゲーム用（ThirdPartyNotices.txt）は、一式のエディタの build player が写す。
# bin にある分は古いことがあるので、どちらもここで作り直す
$notices = Join-Path $WorkTree 'Tools\New-ThirdPartyNotices.ps1'
$noticesRoot = $WorkTree
# 一覧を持たないリポジトリ（検査用の一時のリポジトリ）でも、このスクリプトのリポジトリの一覧で作る
if (-not (Test-Path -LiteralPath $notices)) { $notices = Join-Path $PSScriptRoot 'New-ThirdPartyNotices.ps1'; $noticesRoot = Split-Path -Parent $PSScriptRoot }
foreach ($n in @{ Target = 'Game'; Out = 'ThirdPartyNotices.txt' }, @{ Target = 'Editor'; Out = 'ThirdPartyNotices.Editor.txt' }) {
    $out = & pwsh -NoProfile -File $notices -Root $noticesRoot -Target $n.Target -Bin $bin -Out (Join-Path $dest $n.Out) 2>&1 | ForEach-Object { "$_" }
    if ($LASTEXITCODE -ne 0) { Stop-Package "外部のライブラリのライセンスのまとめ（$($n.Out)）を作れない: $($out -join ' / ')" }
    $out | Where-Object { $_ -notmatch '^OK' } | ForEach-Object { Write-Output "  $($n.Out): $_" }
}

# 起動の確認でエディタがフォルダに書くファイルを zip に混ぜないため、起動の前に zip にする
Compress-Archive -Path (Join-Path $dest '*') -DestinationPath $zip

if (-not $NoSmoke) {
    # 確かめられなかった一式を配らないよう、失敗したら zip を消す
    function Stop-Package([string]$Message) { Remove-Item -LiteralPath $zip -Force -ErrorAction SilentlyContinue; Write-Output "FAIL: $Message"; exit 1 }
    # エラーのメッセージボックスを窓と取り違えないよう、窓の有無でなくタイトルを見る
    function Wait-HubWindow([System.Diagnostics.Process]$HubProc, [string]$How) {
        $deadline = (Get-Date).AddSeconds(60)
        while (-not $HubProc.HasExited -and $HubProc.MainWindowTitle -ne 'SDEngine Hub' -and (Get-Date) -lt $deadline) {
            Start-Sleep -Milliseconds 500
            $HubProc.Refresh()
        }
        if ($HubProc.HasExited) { Stop-Package "一式の$How が起動してすぐ終わった" }
        if ($HubProc.MainWindowTitle -ne 'SDEngine Hub') { Stop-Package "一式の$How が 60 秒でメインウィンドウを出さなかった" }
    }
    # 一式のフォルダだけで DLL と D3D12/ が読めるかを、デバイスを作って環境を出すオプションで確かめる
    $envOut = & (Join-Path $dest 'Runtime.exe') --print-environment 2>&1 | ForEach-Object { "$_" }
    if ($LASTEXITCODE -ne 0) {
        $envOut | Select-Object -Last 10 | ForEach-Object { Write-Output "  $_" }
        Stop-Package "一式の Runtime.exe --print-environment が失敗した（終了コード $LASTEXITCODE）"
    }
    $envOut | Where-Object { $_ -match '^(adapter|driver)=' } | ForEach-Object { Write-Output "  $_" }
    # 一式のフォルダだけで、AI のエージェントが使う 2 つの道具が動くかを確かめる
    $cliOut = & (Join-Path $dest 'Editor.Cli.exe') help --json 2>&1 | ForEach-Object { "$_" }
    if ($LASTEXITCODE -ne 0) { Stop-Package "一式の Editor.Cli.exe help --json が失敗した（終了コード $LASTEXITCODE）: $(($cliOut | Select-Object -Last 5) -join ' / ')" }
    try { $null = ($cliOut -join "`n") | ConvertFrom-Json } catch { Stop-Package "一式の Editor.Cli.exe help --json が JSON を返さない: $(($cliOut | Select-Object -First 5) -join ' / ')" }
    # Editor.Mcp.exe は Assets/ の無いフォルダでは起動しないので、空のプロジェクトを作って渡す
    $mcpProject = Join-Path ([System.IO.Path]::GetTempPath()) ('editor-package-mcp-' + [guid]::NewGuid().ToString('N'))
    $null = New-Item -ItemType Directory -Force -Path (Join-Path $mcpProject 'Assets')
    $psi = [System.Diagnostics.ProcessStartInfo]::new((Join-Path $dest 'Editor.Mcp.exe'))
    $psi.ArgumentList.Add('--project'); $psi.ArgumentList.Add($mcpProject)
    $psi.WorkingDirectory = $dest
    $psi.UseShellExecute = $false
    $psi.RedirectStandardInput = $true; $psi.RedirectStandardOutput = $true; $psi.RedirectStandardError = $true
    $mcpProc = [System.Diagnostics.Process]::Start($psi)
    try {
        $mcpProc.StandardInput.WriteLine('{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"package-check","version":"1.0"}}}')
        $mcpProc.StandardInput.Flush()
        $line = $mcpProc.StandardOutput.ReadLineAsync()
        # 応答しないまま止まったときに、一式の作成が終わらなくならないよう待つ時間を決める
        if (-not $line.Wait(30000)) { Stop-Package '一式の Editor.Mcp.exe が 30 秒で initialize に応答しなかった' }
        $reply = $null
        try { $reply = $line.Result | ConvertFrom-Json } catch { }
        if ($null -eq $reply -or $null -eq $reply.result -or $null -eq $reply.result.serverInfo) {
            Stop-Package "一式の Editor.Mcp.exe の initialize の応答が違う: $($line.Result)"
        }
        Write-Output "  mcp=$($reply.result.serverInfo.name) $($reply.result.serverInfo.version)"
        # 標準入力を閉じると、サーバーは終わる
        $mcpProc.StandardInput.Close()
        if (-not $mcpProc.WaitForExit(10000)) { Stop-Package '一式の Editor.Mcp.exe が標準入力を閉じても終わらない' }
    }
    finally {
        if (-not $mcpProc.HasExited) { & taskkill /PID $mcpProc.Id /T /F 2>&1 | Out-Null }
        Remove-Item -LiteralPath $mcpProject -Recurse -Force -ErrorAction SilentlyContinue
    }
    # 一式の Editor.exe は、プロジェクトの指定が無いと Hub を起動しようとする。メインウィンドウを確かめるため、空のプロジェクトを渡す
    $editorProject = Join-Path ([System.IO.Path]::GetTempPath()) ('editor-package-editor-' + [guid]::NewGuid().ToString('N'))
    $null = New-Item -ItemType Directory -Force -Path (Join-Path $editorProject 'Assets')
    # エディタが起こす Runtime.exe が、利用者の本物のセーブデータに触らないようにする
    $editorArguments = @('--project', "`"$editorProject`"", '--runtime-arg', '--persistent-data-dir',
        '--runtime-arg', "`"$(Join-Path $editorProject 'data')`"")
    $proc = Start-Process -FilePath (Join-Path $dest 'Editor.exe') -ArgumentList $editorArguments -WorkingDirectory $dest -PassThru
    try {
        $deadline = (Get-Date).AddSeconds(60)
        while ($proc.MainWindowHandle -eq 0 -and -not $proc.HasExited -and (Get-Date) -lt $deadline) {
            Start-Sleep -Milliseconds 500
            $proc.Refresh()
        }
        if ($proc.HasExited) { Stop-Package "一式の Editor.exe が起動してすぐ終わった（終了コード $($proc.ExitCode)）" }
        if ($proc.MainWindowHandle -eq 0) { Stop-Package '一式の Editor.exe が 60 秒でメインウィンドウを出さなかった' }
    }
    finally {
        # エディタが起こした Runtime.exe も残さない
        if (-not $proc.HasExited) { & taskkill /PID $proc.Id /T /F 2>&1 | Out-Null }
        Remove-Item -LiteralPath $editorProject -Recurse -Force -ErrorAction SilentlyContinue
    }
    # 利用者のプロジェクトの一覧とフォーカスに触らないよう、設定の場所を一時フォルダにし、窓を前面に出さない
    $hubSettings = Join-Path ([System.IO.Path]::GetTempPath()) ('editor-package-hub-' + [guid]::NewGuid().ToString('N'))
    $null = New-Item -ItemType Directory -Force -Path $hubSettings
    $hubProc = Start-Process -FilePath (Join-Path $dest 'Hub.exe') -ArgumentList @('--settings-dir', "`"$hubSettings`"", '--no-activate') -WorkingDirectory $dest -PassThru
    try { Wait-HubWindow $hubProc 'Hub.exe' }
    finally {
        if (-not $hubProc.HasExited) { & taskkill /PID $hubProc.Id /T /F 2>&1 | Out-Null }
        Remove-Item -LiteralPath $hubSettings -Recurse -Force -ErrorAction SilentlyContinue
    }
    # 引数なしの Editor.exe は、Hub を起動してすぐ終わる。プロセスツリーでは Hub をたどれないので、実行ファイルのパスで見つける。
    # 利用者が開いている Hub を終わらせないよう、起動の前からあるものは除く
    $hubPath = (Get-Item -LiteralPath (Join-Path $dest 'Hub.exe')).FullName
    $oldHubs = @(Get-Process -Name Hub -ErrorAction SilentlyContinue | Where-Object Path -eq $hubPath | ForEach-Object Id)
    function Get-NewHub { Get-Process -Name Hub -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $hubPath -and $_.Id -notin $oldHubs } }
    $proc = Start-Process -FilePath (Join-Path $dest 'Editor.exe') -WorkingDirectory $dest -PassThru
    # 先にハンドルを開いておかないと、終わったあとに終了コードを読めない
    $null = $proc.Handle
    try {
        if (-not $proc.WaitForExit(30000)) { Stop-Package '一式の Editor.exe を引数なしで起動すると、30 秒で終わらなかった' }
        if ($proc.ExitCode -ne 0) { Stop-Package "一式の Editor.exe を引数なしで起動すると、終了コード $($proc.ExitCode) で終わった" }
        $deadline = (Get-Date).AddSeconds(10)
        while ($null -eq ($hubProc = Get-NewHub | Select-Object -First 1) -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 500 }
        if ($null -eq $hubProc) { Stop-Package '一式の Editor.exe を引数なしで起動しても、一式の Hub.exe が起動しなかった' }
        Wait-HubWindow $hubProc '引数なしの Editor.exe から起動した Hub.exe'
    }
    finally {
        if (-not $proc.HasExited) { & taskkill /PID $proc.Id /T /F 2>&1 | Out-Null }
        Get-NewHub | ForEach-Object { & taskkill /PID $_.Id /T /F 2>&1 | Out-Null }
    }
}

Write-Output "OK: $dest（$($files.Count) 個とヘッダ $($headers.Count) 個）と $zip を作った"
exit 0
