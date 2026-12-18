# Runtime.exe と Runtime.Tests.exe が、エンジンの DLL（SDEngine.dll）を使っていることを確かめる。
# 層の静的ライブラリを exe が直にリンクすると、型の表がプロセスの中で 2 つになる。それを、依存する DLL の一覧で見つける。
# 実行: pwsh -NoProfile -File Tests/Check-EngineDll.ps1 [-Root <リポジトリ>] [-Configuration Debug|Release] [-Platform ARM64|x64]
# 終了コード: 0 = 通った、1 = 依存していない exe があるか、exe か dumpbin が無い
param(
    [string]$Root = (Split-Path -Parent $PSScriptRoot),
    [string]$Configuration = 'Debug',
    [string]$Platform = 'ARM64'
)

$ErrorActionPreference = 'Stop'

$build = Join-Path $Root 'Build'
if ($Platform -eq 'x64') { $build = Join-Path $build 'x64' }

# vcvars を呼んだシェルなら PATH にある。無ければ、Visual Studio の場所から探す。
$dumpbin = (Get-Command dumpbin.exe -ErrorAction SilentlyContinue)?.Source
if (-not $dumpbin) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path -LiteralPath $vswhere) {
        $dumpbin = & $vswhere -latest -products * -find 'VC\Tools\MSVC\*\bin\Host*\*\dumpbin.exe' | Select-Object -Last 1
    }
}
if (-not $dumpbin) {
    Write-Output '[ERROR] dumpbin.exe not found'
    exit 1
}

$targets = @(
    (Join-Path $build "bin\$Configuration\Runtime.exe"),
    (Join-Path $build "tests\$Configuration\Runtime.Tests.exe")
)
$errors = New-Object System.Collections.Generic.List[string]
foreach ($exe in $targets) {
    if (-not (Test-Path -LiteralPath $exe)) {
        $errors.Add("not found: $exe")
        continue
    }
    $dependents = & $dumpbin /nologo /dependents $exe
    if (-not ($dependents | Where-Object { $_.Trim() -ieq 'SDEngine.dll' })) {
        $errors.Add("does not depend on SDEngine.dll: $exe")
    }
    # 起動のときに読めるよう、DLL は exe の隣に要る。
    if (-not (Test-Path -LiteralPath (Join-Path (Split-Path -Parent $exe) 'SDEngine.dll'))) {
        $errors.Add("SDEngine.dll is not next to: $exe")
    }
}

if ($errors.Count -gt 0) {
    foreach ($e in $errors) { Write-Output "[ERROR] $e" }
    exit 1
}
Write-Output '[OK] engine dll: Runtime.exe and Runtime.Tests.exe depend on SDEngine.dll'
exit 0
