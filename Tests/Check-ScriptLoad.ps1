# 一時フォルダに作ったプロジェクトのスクリプトをビルドし、Runtime.exe をヘッドレスの撮影で起こす。
# スクリプトのシステムのログが出ることと、Runtime.exe が動いている間に元の DLL を上書きできることを確かめる。
# ビルドは、エディタと同じ Editor.Core の ScriptBuilder を、この pwsh のプロセスに読んで呼ぶ。
param(
    [string]$BinDir = (Join-Path $PSScriptRoot '..\Build\bin\Debug')
)
$ErrorActionPreference = 'Stop'
$MARKER = 'ScriptLoadCheckSystem updated'
$TIMEOUT_SECONDS = 120

$BinDir = (Resolve-Path $BinDir).Path
$configuration = Split-Path $BinDir -Leaf
$cli = Join-Path $BinDir 'Editor.Cli.exe'
$runtime = Join-Path $BinDir 'Runtime.exe'
$core = Join-Path $BinDir 'Editor.Core.dll'
$engineLibrary = Join-Path $BinDir "..\..\lib\$configuration\SDEngine.lib"
foreach ($file in $cli, $runtime, $core, $engineLibrary) {
    if (-not (Test-Path $file)) {
        Write-Output "Script load FAIL: ファイルが無い: $file"
        exit 1
    }
}
$project = Join-Path ([IO.Path]::GetTempPath()) "sdengine-script-load-$PID"
New-Item -ItemType Directory -Force (Join-Path $project 'Assets\Scenes'), (Join-Path $project 'Assets\Scripts') | Out-Null
$process = $null
try {
    function Invoke-Cli {
        $output = & $cli @args --project $project 2>&1
        if ($LASTEXITCODE -ne 0) { throw "Editor.Cli $($args -join ' ') が終了コード $LASTEXITCODE で終わった: $output" }
    }
    Invoke-Cli asset create scene Assets/Scenes --name main
    Invoke-Cli create Assets/Scenes/main.scene Cube
    $settings = Join-Path $project 'Assets\Settings'
    New-Item -ItemType Directory -Force $settings | Out-Null
    Copy-Item (Join-Path $PSScriptRoot '..\Samples\Demo\Assets\Settings\DefaultPipeline.renderpipeline*') $settings

    # 初めの 1 回だけログに書くシステム。毎フレーム書くと、標準出力が大きくなる。
    Set-Content -Path (Join-Path $project 'Assets\Scripts\ScriptLoadCheckSystem.cpp') -Encoding utf8NoBOM -Value @"
#include "Core/FrameTiming.h"
#include "Core/Log.h"
#include "Scene/System.h"
#include "Scene/SystemRegistry.h"

namespace ScriptLoadCheck
{
    struct ScriptLoadCheckSystem final : SDEngine::Scene::ISystem
    {
        bool logged = false;

        void Update(SDEngine::Scene::SystemContext&) override
        {
            if (!this->logged)
            {
                SDEngine::LogInfo("$MARKER");
                this->logged = true;
            }
        }
    };

    SDENGINE_SYSTEM(ScriptLoadCheckSystem, SDEngine::FrameTiming::Simulation, .after = {"TransformSystem"})
}
"@

    Add-Type -Path $core
    $environment = [SDEngine.Editor.Core.Scripts.ScriptBuildEnvironment]::new(
        # エンジンのヘッダが読む外部のヘッダも要る。
        [string[]]@('Runtime', 'External\json\single_include', 'External\entt\src' |
                ForEach-Object { (Resolve-Path (Join-Path $PSScriptRoot "..\$_")).Path }),
        (Resolve-Path $engineLibrary).Path,
        [SDEngine.Editor.Core.Scripts.ScriptBuildConfiguration]$configuration)
    # 既定の引数は PowerShell から省けず、$null は空の文字列になるので、既定の場所を渡す。
    $locator = [SDEngine.Editor.Core.Scripts.VswhereBuildToolsLocator]
    $builder = [SDEngine.Editor.Core.Scripts.ScriptBuilder]::new($locator::new($locator::DefaultVswherePath), $environment)
    $build = $builder.Build($project)
    if (-not $build.Succeeded) { throw "スクリプトのビルドが失敗した: $($build.Errors -join '; ')" }
    $assemblies = @(Get-ChildItem (Join-Path $project 'Library\ScriptAssemblies') -Filter *.dll)
    if ($assemblies.Count -eq 0) { throw 'スクリプトの DLL ができていない' }

    # 上書きを試す間は動いているよう、フレームの数を多くする。確かめたら止める。
    $log = Join-Path $project 'runtime.log'
    $process = Start-Process -FilePath $runtime -PassThru -NoNewWindow -WorkingDirectory $project `
        -RedirectStandardOutput $log -RedirectStandardError (Join-Path $project 'runtime.err') -ArgumentList @(
            '--scene', (Join-Path $project 'Assets\Scenes\main.scene'), '--project-dir', $project,
            '--resolution', '320x180', '--frames', '1000000', '--capture', (Join-Path $project 'out.png'))
    $deadline = (Get-Date).AddSeconds($TIMEOUT_SECONDS)
    $found = $false
    while (-not $found -and (Get-Date) -lt $deadline) {
        # ログの行を待つ間隔。プロセスが終わっていたら、すぐに戻る。
        $exited = $process.WaitForExit(200)
        $found = (Test-Path $log) -and [bool](Select-String -Path $log -SimpleMatch $MARKER -Quiet)
        if ($exited) { break }
    }
    if (-not $found) {
        $tail = if (Test-Path $log) { (Get-Content $log -Tail 5) -join ' / ' } else { '(出力なし)' }
        throw "スクリプトのシステムのログが出ない（最後の行: $tail）"
    }
    $count = @(Select-String -Path $log -SimpleMatch $MARKER).Count
    if ($count -ne 1) { throw "スクリプトのシステムのログが $count 行ある（期待は 1 行。DLL を 2 回読んでいる）" }
    if ($process.HasExited) { throw "上書きを試す前に Runtime.exe が終わった（終了コード $($process.ExitCode)）" }
    foreach ($assembly in $assemblies) {
        try { [IO.File]::WriteAllBytes($assembly.FullName, [IO.File]::ReadAllBytes($assembly.FullName)) }
        catch { throw "Runtime.exe が動いている間に、元の DLL を上書きできない: $($assembly.Name): $_" }
    }
    if ($process.HasExited) { throw "上書きを試している間に Runtime.exe が終わった（終了コード $($process.ExitCode)）" }
    Write-Output "Script load OK ($($assemblies.Name -join ', '))"
}
catch {
    Write-Output "Script load FAIL: $_"
    exit 1
}
finally {
    if ($process -and -not $process.HasExited) {
        $process.Kill()
        $process.WaitForExit()
    }
    Remove-Item -Recurse -Force $project -ErrorAction SilentlyContinue
}
