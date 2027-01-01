# 一時フォルダに作ったプロジェクトのスクリプトを Editor.Cli の script build でビルドし、Runtime.exe を 3 フレームだけ動かす。
# テスト用のアセンブリの DLL が Library/TestAssemblies にできることと、通常の実行がその DLL を読まないことを確かめる。
# そのあと、テスト用の DLL を Library/ScriptAssemblies に写して動かす。
# テスト用のシステムのログが出れば、前の実行でログが出なかった理由が、システムの書き間違いではないと分かる。
# そのあと、同じプロジェクトで Runtime.exe --run-tests play と edit を動かし、終了コードと結果のファイルを確かめる。
# 最後に、デモのプロジェクト（Samples/Demo）で Editor.Cli の test edit と test play を動かし、デモのスクリプトのテストが通ることを確かめる。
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
# 使う人向けの文書が、あって、docs の入口から辿れること。
$docs = Join-Path $PSScriptRoot '..\docs'
if (-not (Test-Path -LiteralPath (Join-Path $docs 'スクリプトのテスト.md'))) {
    Write-Output 'Script tests FAIL: docs/スクリプトのテスト.md が無い'
    exit 1
}
$readme = Join-Path $docs 'README.md'
if (-not (Test-Path -LiteralPath $readme) -or
    -not (Get-Content -LiteralPath $readme -Raw -Encoding utf8).Contains('](スクリプトのテスト.md)')) {
    Write-Output 'Script tests FAIL: docs/README.md から スクリプトのテスト.md へのリンクが無い'
    exit 1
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
    Copy-Item (Join-Path $PSScriptRoot '..\Samples\Demo\Assets\Settings\DefaultPipeline.renderpipeline*') $settings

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

    # ここから、EditMode のテストの実行。テストは、ゲームのアセンブリの関数を呼ぶ。
    # 先に読んだゲームの DLL への参照が解けることを確かめるため。
    function Write-Source([string]$Path, [string]$Text) {
        Set-Content -Path (Join-Path $project $Path) -Encoding utf8NoBOM -Value $Text
    }
    # 終了コードを返す。標準エラーは、標準出力とは別のファイルに書く。エラーのログは標準エラーに出るため。
    function Invoke-RunTests([string]$Case, [string[]]$Arguments) {
        $script:process = Start-Process -FilePath $runtime -PassThru -NoNewWindow -WorkingDirectory $project `
            -RedirectStandardOutput (Join-Path $project "runtime-$Case.log") `
            -RedirectStandardError (Join-Path $project "runtime-$Case.err") -ArgumentList $Arguments
        if (-not $script:process.WaitForExit($TIMEOUT_SECONDS * 1000)) {
            throw "Runtime.exe が $TIMEOUT_SECONDS 秒で終わらない（ケース $Case）"
        }
        $script:process.ExitCode
    }
    # 結果のファイルは、ケースごとに別の名前にする。前のケースのファイルが残ると、「できない」を判定できないため。
    function Get-ResultsPath([string]$Case) { Join-Path $project "results-$Case.json" }
    function Get-BaseArguments([string]$Case) {
        @('--run-tests', 'edit', '--project-dir', $project, '--test-results', (Get-ResultsPath $Case))
    }
    function Assert-ExitCode([string]$Case, [int]$Actual, [int]$Expected) {
        if ($Actual -ne $Expected) {
            $errors = Join-Path $project "runtime-$Case.err"
            $tail = if (Test-Path $errors) { (Get-Content $errors -Tail 5) -join ' / ' } else { '(出力なし)' }
            throw "ケース ${Case}: 終了コードが $Actual（期待は $Expected。標準エラーの最後の行: $tail）"
        }
    }
    function Assert-NoResults([string]$Case) {
        if (Test-Path (Get-ResultsPath $Case)) { throw "ケース ${Case}: 結果のファイルができた" }
    }
    function Assert-ErrorText([string]$Case, [string]$Text) {
        if (-not (Test-Marker (Join-Path $project "runtime-$Case.err") $Text)) {
            throw "ケース ${Case}: 標準エラーに $Text が無い"
        }
    }
    function Build-Scripts {
        $build = (Invoke-Cli script build) -join "`n"
        if (-not ($build | ConvertFrom-Json).ok) { throw "スクリプトのビルドが失敗した: $build" }
    }

    New-Item -ItemType Directory -Force (Join-Path $project 'Assets\Scripts') | Out-Null
    Write-Source 'Assets\GameTests\GameTests.asmdef' '{"testAssembly": true, "references": ["Assembly-Cpp"]}'
    Write-Source 'Assets\Scripts\GameRule.h' "#pragma once`nASSEMBLY_CPP_API int GameRuleValue();"
    Write-Source 'Assets\Scripts\GameRule.cpp' "#include `"GameRule.h`"`nint GameRuleValue() { return 7; }"
    Write-Source 'Assets\GameTests\GameRuleTests.cpp' @"
#include "Scene/ScriptTest.h"

#include "../Scripts/GameRule.h"

SDENGINE_TEST(Pass_One)
{
    SDENGINE_CHECK_EQ(GameRuleValue(), 7);
}

SDENGINE_TEST(Fail_One)
{
    SDENGINE_CHECK_EQ(GameRuleValue(), 8);
}
"@
    Build-Scripts
    if (-not (Test-Path (Join-Path $gameFolder 'Assembly-Cpp.dll'))) { throw 'Assembly-Cpp.dll が Library/ScriptAssemblies にできていない' }
    if (-not (Test-Path $testDll)) { throw 'テスト用の DLL が Library/TestAssemblies にできていない（2 回目のビルド）' }
    # 前の流れで写した DLL が残ると、同じテストが 2 回登録される。
    if (Test-Path (Join-Path $gameFolder 'GameTests.dll')) { throw 'ビルドのあとも、写したテスト用の DLL が Library/ScriptAssemblies に残っている' }

    # ここから、PlayMode のテストの実行。値を毎フレーム 1 足すシステムはゲームのアセンブリに置き、テストは
    # テスト用のアセンブリに置く。シーンの Cube は、描画のシステムが GPU なしで動くことも確かめる。
    Write-Source 'Assets\Scripts\PlayModeValue.h' @"
#pragma once

#include <cstdint>

struct PlayModeValue
{
    int32_t value = 0;
};
"@
    Write-Source 'Assets\Scripts\PlayModeValue.h.meta' "fileFormatVersion: 2`nguid: cccccccccccccccccccccccccccccccc`nDefaultImporter:`n  userData: `"`""
    Write-Source 'Assets\Scripts\PlayModeValue.cpp' @"
#include "PlayModeValue.h"

#include "Core/Reflection/ClassId.h"
#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

SDENGINE_COMPONENT(PlayModeValue, "Script", SDEngine::ClassId::Script, SDENGINE_FIELD(value))
"@
    Write-Source 'Assets\Scripts\PlayModeValueSystem.cpp' @"
#include "PlayModeValue.h"

#include "Core/FrameTiming.h"
#include "Scene/Scene.h"
#include "Scene/System.h"
#include "Scene/SystemRegistry.h"

struct PlayModeValueSystem final : SDEngine::Scene::ISystem
{
    void Update(SDEngine::Scene::SystemContext& context) override
    {
        context.scene.ForEach<PlayModeValue>(
            [](SDEngine::Scene::Entity entity) { entity.Get<PlayModeValue>().value += 1; });
    }
};

SDENGINE_SYSTEM(PlayModeValueSystem, SDEngine::FrameTiming::Simulation)
"@
    Write-Source 'Assets\GameTests\PlayModeValueTests.cpp' @"
#include "Scene/Scene.h"
#include "Scene/ScriptTest.h"

#include "../Scripts/PlayModeValue.h"

SDENGINE_PLAY_TEST(PlayModeValueSteps, "Assets/Scenes/main.scene")
{
    int32_t entity_count = 0;
    int32_t value = 0;
    const auto read = [&](SDEngine::Scene::Entity entity) {
        ++entity_count;
        value = entity.Get<PlayModeValue>().value;
    };
    ctx.GetScene().ForEach<PlayModeValue>(read);
    SDENGINE_CHECK_EQ(entity_count, 1);
    SDENGINE_CHECK_EQ(value, 5);

    ctx.Step(10);
    ctx.GetScene().ForEach<PlayModeValue>(read);
    SDENGINE_CHECK_EQ(entity_count, 2);
    SDENGINE_CHECK_EQ(value, 15);
}
"@
    # add-component が使う型情報と、テスト用の DLL の両方を、ここで新しくする。
    Build-Scripts
    $created = (Invoke-Cli create Assets/Scenes/main.scene CreateEmpty --name PlayModeValue) -join "`n"
    $valueEntity = ($created | ConvertFrom-Json).id
    if (-not $valueEntity) { throw "PlayMode の準備: create の出力に id が無い: $created" }
    Invoke-Cli add-component Assets/Scenes/main.scene $valueEntity PlayModeValue | Out-Null
    Invoke-Cli set-field Assets/Scenes/main.scene $valueEntity PlayModeValue.value 5 | Out-Null

    Assert-ExitCode 'play' (Invoke-RunTests 'play' @('--run-tests', 'play', '--project-dir', $project,
            '--test-results', (Get-ResultsPath 'play'))) 0
    $play = Get-Content -Raw (Get-ResultsPath 'play') | ConvertFrom-Json
    $tests = @($play.tests)
    $summary = ($tests | ForEach-Object { "$($_.assembly).$($_.name)=$($_.passed),frames=$($_.frames)" }) -join ';'
    if ($play.mode -ne 'play' -or $summary -ne 'GameTests.PlayModeValueSteps=True,frames=10') {
        throw "ケース play: 結果が違う: mode=$($play.mode) $summary"
    }

    # 偽の入力。テスト用の DLL から ScriptTest.h を読めることと、仮想関数の呼び出しが exe に届くことを確かめる。
    # 前のケースの件数を変えないように、ここで足す。
    Write-Source 'Assets\GameTests\PlayModeFakeInputTests.cpp' @"
#include "Core/FrameTiming.h"
#include "Scene/Input.h"
#include "Scene/KeyCode.h"
#include "Scene/Scene.h"
#include "Scene/ScriptTest.h"
#include "Scene/System.h"
#include "Scene/SystemRegistry.h"

#include "../Scripts/PlayModeValue.h"

struct PlayModeKeySystem final : SDEngine::Scene::ISystem
{
    void Update(SDEngine::Scene::SystemContext& context) override
    {
        if (SDEngine::Scene::Input(context.play_input).GetKeyDown(SDEngine::Scene::KeyCode::Space))
        {
            context.scene.ForEach<PlayModeValue>(
                [](SDEngine::Scene::Entity entity) { entity.Get<PlayModeValue>().value += 100; });
        }
    }
};

SDENGINE_SYSTEM(PlayModeKeySystem, SDEngine::FrameTiming::Initialization, .after = {"PlayInputSystem"})

SDENGINE_PLAY_TEST(PlayModeFakeInput, "Assets/Scenes/main.scene")
{
    ctx.PressKey(SDEngine::Scene::KeyCode::Space);
    ctx.Step(2);
    int32_t value = 0;
    ctx.GetScene().ForEach<PlayModeValue>(
        [&](SDEngine::Scene::Entity entity) { value = entity.Get<PlayModeValue>().value; });
    SDENGINE_CHECK_EQ(value, 107);
}
"@
    Build-Scripts
    Assert-ExitCode 'fake-input' (Invoke-RunTests 'fake-input' @('--run-tests', 'play', '--project-dir', $project,
            '--test-results', (Get-ResultsPath 'fake-input'), '--test-filter', 'PlayModeFakeInput')) 0
    $tests = @((Get-Content -Raw (Get-ResultsPath 'fake-input') | ConvertFrom-Json).tests)
    $summary = ($tests | ForEach-Object { "$($_.assembly).$($_.name)=$($_.passed),frames=$($_.frames)" }) -join ';'
    if ($summary -ne 'GameTests.PlayModeFakeInput=True,frames=2') { throw "ケース fake-input: 結果が違う: $summary" }

    # PlayMode のテストを足しても、edit の結果の件数は変わらない。
    Assert-ExitCode '1' (Invoke-RunTests '1' (Get-BaseArguments '1')) 1
    $tests = @((Get-Content -Raw (Get-ResultsPath '1') | ConvertFrom-Json).tests)
    $summary = ($tests | ForEach-Object { "$($_.assembly).$($_.name)=$($_.passed)" }) -join ','
    if ($summary -ne 'GameTests.Fail_One=False,GameTests.Pass_One=True') { throw "ケース 1: 結果が違う: $summary" }

    Assert-ExitCode '2' (Invoke-RunTests '2' ((Get-BaseArguments '2') + @('--test-filter', 'Pass_One'))) 0
    $tests = @((Get-Content -Raw (Get-ResultsPath '2') | ConvertFrom-Json).tests)
    $summary = ($tests | ForEach-Object { "$($_.name)=$($_.passed)" }) -join ','
    if ($summary -ne 'Pass_One=True') { throw "ケース 2: 結果が違う: $summary" }

    Assert-ExitCode '3' (Invoke-RunTests '3' @('--run-tests', 'edit', '--project-dir', $project)) 2

    $missing = Join-Path $project 'missing'
    Assert-ExitCode '4' (Invoke-RunTests '4' @('--run-tests', 'edit', '--project-dir', $project, '--test-results',
            (Join-Path $missing 'results.json'))) 2
    if (Test-Path $missing) { throw 'ケース 4: 結果のファイルのフォルダができた' }

    $brokenTest = Join-Path $project 'Library\TestAssemblies\Broken.dll'
    Set-Content -Path $brokenTest -Encoding utf8NoBOM -Value 'DLL ではない中身'
    Assert-ExitCode '5' (Invoke-RunTests '5' (Get-BaseArguments '5')) 2
    Assert-NoResults '5'
    Remove-Item $brokenTest

    $brokenGame = Join-Path $gameFolder 'Broken.dll'
    Set-Content -Path $brokenGame -Encoding utf8NoBOM -Value 'DLL ではない中身'
    Assert-ExitCode '6' (Invoke-RunTests '6' (Get-BaseArguments '6')) 2
    Assert-NoResults '6'
    Remove-Item $brokenGame

    $duplicate = Join-Path $project 'Assets\GameTests\DuplicateTests.cpp'
    Write-Source 'Assets\GameTests\DuplicateTests.cpp' "#include `"Scene/ScriptTest.h`"`n`nSDENGINE_TEST(Pass_One)`n{`n}"
    Build-Scripts
    Assert-ExitCode '7' (Invoke-RunTests '7' (Get-BaseArguments '7')) 2
    Assert-ErrorText '7' 'GameTests.Pass_One'
    Assert-NoResults '7'
    Remove-Item $duplicate

    # テスト用でないアセンブリでは、マクロを使った場所がコンパイルエラーになる。
    $notATest = Join-Path $project 'Assets\Scripts\NotATest.cpp'
    Write-Source 'Assets\Scripts\NotATest.cpp' "#include `"Scene/ScriptTest.h`"`n`nSDENGINE_TEST(Not_A_Test)`n{`n}"
    $build = (& $cli script build --project $project 2>&1) -join "`n"
    if (($build | ConvertFrom-Json).ok) { throw 'ケース 8: テスト用でないアセンブリで SDENGINE_TEST を使っても、ビルドが通った' }
    if ($build -notmatch 'NotATest\.cpp' -or $build -notmatch 'C2338') { throw "ケース 8: エラーが NotATest.cpp の C2338 でない: $build" }
    Remove-Item $notATest

    $missingProject = Join-Path $project 'missing-project'
    Assert-ExitCode '9' (Invoke-RunTests '9' @('--run-tests', 'edit', '--project-dir', $missingProject,
            '--test-results', (Get-ResultsPath '9'))) 2
    Assert-ErrorText '9' 'missing-project'
    Assert-NoResults '9'

    $demoProject = (Resolve-Path (Join-Path $PSScriptRoot '..\Samples\Demo')).Path
    $demoTests = foreach ($mode in 'edit', 'play') {
        $output = (& $cli test $mode --project $demoProject) -join "`n"
        if ($LASTEXITCODE -ne 0) { throw "デモの test ${mode}: 終了コード ${LASTEXITCODE}: $output" }
        $result = $output | ConvertFrom-Json
        if (-not $result.ok) { throw "デモの test ${mode}: ok が真でない: $output" }
        $result.tests
    }
    foreach ($script in 'TimeOfDay', 'ClipKeyInput', 'OrbitCamera', 'SceneSwitcher', 'WalkInput', 'CharacterWalk') {
        if (@($demoTests | Where-Object { $_.name -clike "*$script*" }).Count -eq 0) {
            throw "デモのテストに、名前に $script を含むものが無い"
        }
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
