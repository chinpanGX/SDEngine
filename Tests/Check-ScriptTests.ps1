# 一時フォルダに作ったプロジェクトのスクリプトを Editor.Cli の script build でビルドし、Runtime.exe を 3 フレームだけ動かす。
# テスト用のアセンブリの DLL が Library/TestAssemblies にできることと、通常の実行がその DLL を読まないことを確かめる。
# そのあと、テスト用の DLL を Library/ScriptAssemblies に写して動かす。
# テスト用のシステムのログが出れば、前の実行でログが出なかった理由が、システムの書き間違いではないと分かる。
param(
    [string]$BinDir = (Join-Path $PSScriptRoot '..\Build\bin\Debug')
)
$ErrorActionPreference = 'Stop'
$GAME_MARKER = 'ScriptTestsCheck game system updated'
$TEST_MARKER = 'ScriptTestsCheck test system updated'
$TIMEOUT_SECONDS = 120

$BinDir = (Resolve-Path $BinDir).Path
$cli = Join-Path $BinDir 'Editor.Cli.exe'
$runtime = Join-Path $BinDir 'Runtime.exe'
foreach ($file in $cli, $runtime) {
    if (-not (Test-Path $file)) {
        Write-Output "Script tests FAIL: ファイルが無い: $file"
        exit 1
    }
}
$project = Join-Path ([IO.Path]::GetTempPath()) "sdengine-script-tests-$PID"
New-Item -ItemType Directory -Force (Join-Path $project 'Assets\Scenes'), (Join-Path $project 'Assets\Game'),
    (Join-Path $project 'Assets\GameTests') | Out-Null
$process = $null
try {
    function Invoke-Cli {
        $output = & $cli @args --project $project 2>&1
        if ($LASTEXITCODE -ne 0) { throw "Editor.Cli $($args -join ' ') が終了コード $LASTEXITCODE で終わった: $output" }
        $output
    }
    # Update のたびに、決まった文をログに 1 行書くシステムの .cpp を書く。
    function Write-MarkerSystem([string]$Path, [string]$Namespace, [string]$Name, [string]$Marker) {
        Set-Content -Path (Join-Path $project $Path) -Encoding utf8NoBOM -Value @"
#include "Core/FrameTiming.h"
#include "Core/Log.h"
#include "Scene/System.h"
#include "Scene/SystemRegistry.h"

namespace $Namespace
{
    struct $Name final : SDEngine::Scene::ISystem
    {
        void Update(SDEngine::Scene::SystemContext&) override
        {
            SDEngine::LogInfo("$Marker");
        }
    };

    SDENGINE_SYSTEM($Name, SDEngine::FrameTiming::Simulation, .after = {"TransformSystem"})
}
"@
    }
    # Runtime.exe を 3 フレームだけ動かし、ログのファイルのパスを返す。
    function Invoke-Runtime([string]$Name) {
        $log = Join-Path $project "$Name.log"
        $script:process = Start-Process -FilePath $runtime -PassThru -NoNewWindow -WorkingDirectory $project `
            -RedirectStandardOutput $log -RedirectStandardError (Join-Path $project "$Name.err") -ArgumentList @(
                '--scene', (Join-Path $project 'Assets\Scenes\main.scene'), '--frames', '3', '--project-dir', $project)
        if (-not $script:process.WaitForExit($TIMEOUT_SECONDS * 1000)) {
            throw "Runtime.exe が $TIMEOUT_SECONDS 秒で終わらない（$Name）"
        }
        if ($script:process.ExitCode -ne 0) {
            $tail = if (Test-Path $log) { (Get-Content $log -Tail 5) -join ' / ' } else { '(出力なし)' }
            throw "Runtime.exe が終了コード $($script:process.ExitCode) で終わった（$Name。最後の行: $tail）"
        }
        $log
    }
    function Test-Marker([string]$Log, [string]$Marker) {
        [bool](Select-String -Path $Log -SimpleMatch $Marker -Quiet)
    }

    Invoke-Cli asset create scene Assets/Scenes --name main | Out-Null
    Invoke-Cli create Assets/Scenes/main.scene Cube | Out-Null
    $settings = Join-Path $project 'Assets\Settings'
    New-Item -ItemType Directory -Force $settings | Out-Null
    Copy-Item (Join-Path $PSScriptRoot '..\Assets\Settings\DefaultPipeline.renderpipeline*') $settings

    Set-Content -Path (Join-Path $project 'Assets\Game\Game.asmdef') -Encoding utf8NoBOM -Value '{}'
    Write-MarkerSystem 'Assets\Game\GameMarkerSystem.cpp' 'ScriptTestsCheckGame' 'GameMarkerSystem' $GAME_MARKER
    Set-Content -Path (Join-Path $project 'Assets\GameTests\GameTests.asmdef') -Encoding utf8NoBOM -Value '{"testAssembly": true}'
    Write-MarkerSystem 'Assets\GameTests\TestMarkerSystem.cpp' 'ScriptTestsCheckTests' 'TestMarkerSystem' $TEST_MARKER

    $build = (Invoke-Cli script build) -join "`n"
    if (-not ($build | ConvertFrom-Json).ok) { throw "スクリプトのビルドが失敗した: $build" }
    $testDll = Join-Path $project 'Library\TestAssemblies\GameTests.dll'
    $gameFolder = Join-Path $project 'Library\ScriptAssemblies'
    if (-not (Test-Path $testDll)) { throw 'テスト用の DLL が Library/TestAssemblies にできていない' }
    if (Test-Path (Join-Path $gameFolder 'GameTests.dll')) { throw 'テスト用の DLL が Library/ScriptAssemblies にある' }

    $log = Invoke-Runtime 'normal'
    if (-not (Test-Marker $log $GAME_MARKER)) { throw 'ゲームのシステムのログが出ない' }
    if (Test-Marker $log $TEST_MARKER) { throw '通常の実行で、テスト用のシステムのログが出た（テスト用の DLL を読んでいる）' }

    Copy-Item $testDll $gameFolder
    $log = Invoke-Runtime 'with-test-dll'
    if (-not (Test-Marker $log $TEST_MARKER)) {
        throw 'テスト用の DLL を Library/ScriptAssemblies に置いても、テスト用のシステムのログが出ない'
    }
    Write-Output 'Script tests OK'
}
catch {
    Write-Output "Script tests FAIL: $_"
    exit 1
}
finally {
    if ($process -and -not $process.HasExited) {
        $process.Kill()
        $process.WaitForExit()
    }
    Remove-Item -Recurse -Force $project -ErrorAction SilentlyContinue
}
