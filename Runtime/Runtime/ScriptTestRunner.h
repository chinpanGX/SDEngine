#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "Core/Result.h"
#include "Scene/ScriptTest.h"

namespace SDEngine
{
    // --run-tests の種類。
    enum class ScriptTestMode : uint8_t
    {
        Edit,
    };

    struct ScriptTestRequest
    {
        std::filesystem::path project_directory;
        // <アセンブリ>.<テスト> に部分一致で当てる正規表現。空なら、すべてのテスト。
        std::string filter;
    };

    struct ScriptTestResult
    {
        std::string assembly;
        std::string name;
        bool passed = false;
        std::vector<Testing::TestFailure> failures;
    };

    // 登録されている EditMode のテストを、アセンブリの名前、テストの名前の順に実行する。DLL は読まない。
    // 始められないときは、理由を返す。そのときは、テストを 1 つも実行しない。
    [[nodiscard]] Result<std::vector<ScriptTestResult>, std::string> RunScriptTests(const ScriptTestRequest& request);

    // RunScriptTests の結果を、結果のファイルに書き、Runtime.exe の終了コードを返す。
    // 結果のファイルのフォルダは作らない。書けないときは、引数の誤りの終了コードを返す。
    [[nodiscard]] int32_t RunScriptTestsToFile(const ScriptTestRequest& request,
                                               const std::filesystem::path& results_path);
}
