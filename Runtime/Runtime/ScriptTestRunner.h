#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "Core/Result.h"
#include "Scene/ScriptTest.h"
#include "Scene/SystemRegistry.h"

namespace SDEngine
{
    struct CommandLineOptions;
    class TaskScheduler;

    // --run-tests の種類。
    enum class ScriptTestMode : uint8_t
    {
        Edit,
        Play,
    };

    struct ScriptTestRequest
    {
        std::filesystem::path project_directory;
        // <アセンブリ>.<テスト> に部分一致で当てる正規表現。空なら、すべてのテスト。
        std::string filter;
        ScriptTestMode mode = ScriptTestMode::Edit;
    };

    struct ScriptTestResult
    {
        std::string assembly;
        std::string name;
        bool passed = false;
        std::vector<Testing::TestFailure> failures;
        // 終わったフレームの数。Play だけで使う。
        uint32_t frames = 0;
    };

    // 登録されている、request.mode の種類のテストを、アセンブリの名前、テストの名前の順に実行する。DLL は読まない。
    // 始められないときは、理由を返す。そのときは、テストを 1 つも実行しない。
    // systems は、Play の順番に入れるシステム。順番を組めないときも、理由を返す。Edit では使わない。
    // 外から渡せる形なのは、システムの登録表がプロセスに 1 つで、順番を組めない組を足すと元に戻せないため。
    // Play は、テストごとに TaskScheduler を作る。呼ぶスレッドに、TaskScheduler があってはいけない。
    [[nodiscard]] Result<std::vector<ScriptTestResult>, std::string> RunScriptTests(
        const ScriptTestRequest& request,
        std::span<const Scene::SystemDesc> systems = Scene::SystemRegistry::Get().GetSystems());

    // RunScriptTests の結果を、結果のファイルに書き、Runtime.exe の終了コードを返す。
    // 結果のファイルのフォルダは作らない。書けないときは、引数の誤りの終了コードを返す。
    [[nodiscard]] int32_t RunScriptTestsToFile(
        const ScriptTestRequest& request, const std::filesystem::path& results_path,
        std::span<const Scene::SystemDesc> systems = Scene::SystemRegistry::Get().GetSystems());

    // --run-tests の起動の全体。テスト用の DLL を読み、テストを実行し、Runtime.exe の終了コードを返す。
    // options の run_tests、project_dir、test_results_path が入っていること（引数の解析が確かめる）。
    // all_scripts_loaded は、ゲームの DLL をすべて読めたか。読めていなければ、テストを実行しない。
    // Play では、テストごとにスケジューラを作るので、scheduler を空にする。
    [[nodiscard]] int32_t RunScriptTestsFromCommandLine(const CommandLineOptions& options, bool all_scripts_loaded,
                                                        std::optional<TaskScheduler>& scheduler);
}
