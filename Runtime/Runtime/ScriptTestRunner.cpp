#include "Runtime/ScriptTestRunner.h"

#include <algorithm>
#include <exception>
#include <format>
#include <fstream>
#include <new>
#include <regex>
#include <tuple>

#include <nlohmann/json.hpp>

#include "Asset/AssetRegistry.h"
#include "Asset/PrefabExpander.h"
#include "Core/Log.h"
#include "Runtime/ExitCodes.h"

namespace SDEngine
{
    namespace
    {
        std::string DescribeException(const std::exception_ptr& exception)
        {
            try
            {
                std::rethrow_exception(exception);
            }
            catch (const std::exception& error)
            {
                return std::format("例外: {}", error.what());
            }
            catch (...)
            {
                return "例外: std::exception でない型";
            }
        }

        std::vector<Testing::TestFailure> RunOne(const Testing::EditTest& test, Testing::EditContext& context)
        {
            // 前の残りを、このテストの失敗にしない。
            std::ignore = Testing::TakeTestFailures();
            try
            {
                test.function(context);
            }
            catch (const Testing::TestAborted&)
            {
                // 理由は、投げる前に記録してある。
            }
            catch (const std::bad_alloc&)
            {
                throw;
            }
            catch (...)
            {
                // 例外からは投げた行が分からないので、テストを書いた場所にする。
                Testing::RecordTestFailure(test.file, test.line, DescribeException(std::current_exception()));
            }
            return Testing::TakeTestFailures();
        }
    }

    Result<std::vector<ScriptTestResult>, std::string> RunScriptTests(const ScriptTestRequest& request)
    {
        const std::span<const Testing::EditTest> registered = Testing::GetEditTests();
        std::vector<Testing::EditTest> tests(registered.begin(), registered.end());
        std::ranges::sort(tests, [](const Testing::EditTest& left, const Testing::EditTest& right) {
            return std::tie(left.assembly, left.name) < std::tie(right.assembly, right.name);
        });
        // 絞り込みで外れるテストの重なりも、黙って通さない。
        const auto duplicate =
            std::ranges::adjacent_find(tests, [](const Testing::EditTest& left, const Testing::EditTest& right) {
                return left.assembly == right.assembly && left.name == right.name;
            });
        if (duplicate != tests.end())
        {
            return std::unexpected(std::format("同じアセンブリに同じ名前のテストが 2 つある: {}.{}",
                                               duplicate->assembly, duplicate->name));
        }

        if (!request.filter.empty())
        {
            try
            {
                const std::regex filter(request.filter);
                std::erase_if(tests, [&filter](const Testing::EditTest& test) {
                    return !std::regex_search(test.assembly + "." + test.name, filter);
                });
            }
            catch (const std::regex_error& error)
            {
                return std::unexpected(
                    std::format("テストの絞り込みが正規表現でない: {}: {}", request.filter, error.what()));
            }
        }

        Asset::AssetRegistry registry;
        registry.Scan(request.project_directory);
        const Asset::PrefabTextSource prefabs = Asset::MakePrefabTextSource(registry, request.project_directory);
        const Asset::ScriptTypeSource scripts = Asset::MakeScriptTypeSource(registry);

        std::vector<ScriptTestResult> results;
        results.reserve(tests.size());
        for (const Testing::EditTest& test : tests)
        {
            Testing::EditContext context(request.project_directory, prefabs, scripts);
            std::vector<Testing::TestFailure> failures = RunOne(test, context);
            results.push_back({.assembly = test.assembly,
                               .name = test.name,
                               .passed = failures.empty(),
                               .failures = std::move(failures)});
        }
        return results;
    }

    int32_t RunScriptTestsToFile(const ScriptTestRequest& request, const std::filesystem::path& results_path)
    {
        const auto results = RunScriptTests(request);
        if (!results)
        {
            LogError(results.error());
            return ExitCode::BAD_ARGUMENTS;
        }

        bool all_passed = true;
        nlohmann::json tests = nlohmann::json::array();
        for (const ScriptTestResult& result : *results)
        {
            all_passed = all_passed && result.passed;
            nlohmann::json failures = nlohmann::json::array();
            for (const Testing::TestFailure& failure : result.failures)
            {
                failures.push_back({{"file", failure.file}, {"line", failure.line}, {"message", failure.message}});
            }
            tests.push_back({{"assembly", result.assembly},
                             {"name", result.name},
                             {"passed", result.passed},
                             {"failures", std::move(failures)}});
        }
        const nlohmann::json document = {{"mode", "edit"}, {"tests", std::move(tests)}};
        // 例外の文が UTF-8 でないと、既定の dump は例外を投げる。読めない字を置き換えて書く。
        const std::string text = document.dump(2, ' ', false, nlohmann::json::error_handler_t::replace);

        std::ofstream file(results_path, std::ios::binary | std::ios::trunc);
        file << text << '\n';
        file.flush();
        if (!file.good())
        {
            LogError(std::format("テストの結果のファイルを書けない: {}", results_path.string()));
            return ExitCode::BAD_ARGUMENTS;
        }
        return all_passed ? ExitCode::PASS : ExitCode::FAIL;
    }
}
