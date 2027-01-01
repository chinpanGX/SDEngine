#include "Runtime/ScriptTestRunner.h"

#include <algorithm>
#include <exception>
#include <format>
#include <fstream>
#include <new>
#include <optional>
#include <regex>
#include <string_view>
#include <tuple>
#include <utility>

#include <nlohmann/json.hpp>

#include "Asset/AssetRegistry.h"
#include "Asset/PrefabExpander.h"
#include "Core/Log.h"
#include "Core/TaskScheduler.h"
#include "Core/TerminateHandler.h"
#include "Runtime/AnimationLibrary.h"
#include "Runtime/CommandLine.h"
#include "Runtime/ExitCodes.h"
#include "Runtime/PhysicsMaterialLibrary.h"
#include "Runtime/PhysicsMeshLibrary.h"
#include "Runtime/ScriptAssemblyLoader.h"
#include "Runtime/ScriptTestPlayContext.h"
#include "Scene/Animation/AnimationProvider.h"
#include "Scene/SaveFile.h"
#include "Scene/SystemSchedule.h"
#include "Scene/UI/UiFonts.h"
#include "Asset/Font/FontLibrary.h"

namespace SDEngine
{
    namespace
    {
        // body の例外を、失敗の記録にする。file と line は、例外のときの失敗の場所。
        template <typename Body> void RunGuarded(std::string_view file, uint32_t line, Body&& body)
        {
            try
            {
                std::forward<Body>(body)();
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
                Testing::RecordTestFailure(file, line, DescribeException(std::current_exception()));
            }
        }

        // 実行するテストを、実行の順に並べて返す。
        template <typename Test>
        Result<std::vector<Test>, std::string> SelectTests(std::span<const Test> registered, std::string_view filter)
        {
            std::vector<Test> tests(registered.begin(), registered.end());
            std::ranges::sort(tests, [](const Test& left, const Test& right) {
                return std::tie(left.assembly, left.name) < std::tie(right.assembly, right.name);
            });
            // 絞り込みで外れるテストの重なりも、黙って通さない。
            const auto duplicate = std::ranges::adjacent_find(tests, [](const Test& left, const Test& right) {
                return left.assembly == right.assembly && left.name == right.name;
            });
            if (duplicate != tests.end())
            {
                return std::unexpected(std::format("同じアセンブリに同じ名前のテストが 2 つある: {}.{}",
                                                   duplicate->assembly, duplicate->name));
            }

            if (!filter.empty())
            {
                try
                {
                    const std::regex pattern(filter.begin(), filter.end());
                    std::erase_if(tests, [&pattern](const Test& test) {
                        return !std::regex_search(test.assembly + "." + test.name, pattern);
                    });
                }
                catch (const std::regex_error& error)
                {
                    return std::unexpected(
                        std::format("テストの絞り込みが正規表現でない: {}: {}", filter, error.what()));
                }
            }
            return tests;
        }

        ScriptTestResult RunPlayTest(const Testing::PlayTest& test, const ScriptTestRequest& request,
                                     const Scene::SystemSchedule& schedule, const Asset::PrefabTextSource& prefabs,
                                     const Asset::ScriptTypeSource& scripts, const Asset::AssetRegistry& registry)
        {
            // 前の残りを、このテストの失敗にしない。
            std::ignore = Testing::TakeTestFailures();
            // スケジューラより後に破棄する。スケジューラの破棄で捨てられる続きと、ワーカーで動いている処理が、
            // シーンに触ることがあるため。
            std::optional<RuntimePlayContext> context;
            uint32_t frames = 0;
            {
                // テストごとに作る。使い回すと、前のテストが残した続きが、破棄済みのシーンに触る。
                TaskScheduler scheduler;
                RunGuarded(test.file, test.line, [&] {
                    // システムのコンストラクタは、ここで動く。
                    context.emplace(request.project_directory, schedule, prefabs, scripts, &registry);
                    if (auto loaded = context->LoadScene(test.scene_path); !loaded)
                    {
                        Testing::RecordTestFailure(test.scene_path, loaded.error().line,
                                                   std::move(loaded.error().message));
                        return;
                    }
                    test.function(*context);
                });
                // スケジューラを壊すと、ワーカーの列に残った書き込みが捨てられる。
                Scene::FlushSaveFiles();
                frames = context ? context->GetFrameCount() : 0;
            }
            std::vector<Testing::TestFailure> failures = Testing::TakeTestFailures();
            return {.assembly = test.assembly,
                    .name = test.name,
                    .passed = failures.empty(),
                    .failures = std::move(failures),
                    .frames = frames};
        }
    }

    Result<std::vector<ScriptTestResult>, std::string> RunScriptTests(const ScriptTestRequest& request,
                                                                      std::span<const Scene::SystemDesc> systems)
    {
        const bool is_play = request.mode == ScriptTestMode::Play;
        // Edit は、システムを動かさない。順番を組めなくても、Edit のテストは実行できる。
        std::optional<Scene::SystemSchedule> schedule;
        if (is_play)
        {
            auto built = Scene::BuildSchedule(systems);
            if (!built)
            {
                return std::unexpected(std::move(built.error().message));
            }
            schedule.emplace(std::move(*built));
        }
        auto edit_tests =
            SelectTests(is_play ? std::span<const Testing::EditTest>() : Testing::GetEditTests(), request.filter);
        if (!edit_tests)
        {
            return std::unexpected(std::move(edit_tests.error()));
        }
        auto play_tests =
            SelectTests(is_play ? Testing::GetPlayTests() : std::span<const Testing::PlayTest>(), request.filter);
        if (!play_tests)
        {
            return std::unexpected(std::move(play_tests.error()));
        }

        // prefabs と scripts は registry を参照する。全部のテストが終わるまで生かす。
        Asset::AssetRegistry registry;
        registry.Scan(request.project_directory);
        const Asset::PrefabTextSource prefabs = Asset::MakePrefabTextSource(registry, request.project_directory);
        const Asset::ScriptTypeSource scripts = Asset::MakeScriptTypeSource(registry);
        // Play mode のテストの Collider が、Material の値を引けるようにする。ファイルの変更は見ない。
        const PhysicsMaterialLibrary physics_materials(registry, request.project_directory);
        // Mesh Collider の形も同じ。
        const PhysicsMeshLibrary physics_meshes(registry, request.project_directory);
        // Animator Controller とクリップも同じ。
        AnimationLibrary animations(registry, request.project_directory);
        Scene::SetAnimationProvider(&animations);
        // Play mode のテストの Input Field が、字を並べられるようにする。
        Asset::FontLibrary fonts(registry, request.project_directory);
        Scene::SetUiFonts(&fonts);

        std::vector<ScriptTestResult> results;
        results.reserve(edit_tests->size() + play_tests->size());
        for (const Testing::EditTest& test : *edit_tests)
        {
            // 前の残りを、このテストの失敗にしない。
            std::ignore = Testing::TakeTestFailures();
            Testing::EditContext context(request.project_directory, prefabs, scripts);
            RunGuarded(test.file, test.line, [&] { test.function(context); });
            std::vector<Testing::TestFailure> failures = Testing::TakeTestFailures();
            results.push_back({.assembly = test.assembly,
                               .name = test.name,
                               .passed = failures.empty(),
                               .failures = std::move(failures)});
        }
        for (const Testing::PlayTest& test : *play_tests)
        {
            results.push_back(RunPlayTest(test, request, *schedule, prefabs, scripts, registry));
        }
        Scene::SetAnimationProvider(nullptr);
        Scene::SetUiFonts(nullptr);
        return results;
    }

    int32_t RunScriptTestsToFile(const ScriptTestRequest& request, const std::filesystem::path& results_path,
                                 std::span<const Scene::SystemDesc> systems)
    {
        const bool is_play = request.mode == ScriptTestMode::Play;
        const auto results = RunScriptTests(request, systems);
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
            nlohmann::json test = {{"assembly", result.assembly},
                                   {"name", result.name},
                                   {"passed", result.passed},
                                   {"failures", std::move(failures)}};
            if (is_play)
            {
                test["frames"] = result.frames;
            }
            tests.push_back(std::move(test));
        }
        const nlohmann::json document = {{"mode", is_play ? "play" : "edit"}, {"tests", std::move(tests)}};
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

    int32_t RunScriptTestsFromCommandLine(const CommandLineOptions& options, bool all_scripts_loaded,
                                          std::optional<TaskScheduler>& scheduler)
    {
        const std::filesystem::path& project_directory = *options.project_dir;
        if (std::error_code error; !std::filesystem::is_directory(project_directory, error))
        {
            // 無いフォルダを空のプロジェクトとして扱うと、テストが 0 件の成功になる。
            LogError(std::format("--project-dir のフォルダが無い: {}", project_directory.string()));
            return ExitCode::BAD_ARGUMENTS;
        }
        // テスト用の DLL は、ゲームの DLL を参照する。ゲームの DLL を読めないときは、読みにいかない。
        if (!(all_scripts_loaded && LoadAllScriptAssemblies(project_directory, TEST_ASSEMBLIES_FOLDER)))
        {
            LogError("スクリプトの DLL を読めなかったので、テストを実行しない");
            return ExitCode::BAD_ARGUMENTS;
        }
        if (*options.run_tests == ScriptTestMode::Play)
        {
            // PlayMode のテストは、テストごとにスケジューラを作る。同時に 2 つは作れない。
            scheduler.reset();
        }
        return RunScriptTestsToFile({.project_directory = project_directory,
                                     .filter = options.test_filter.value_or(""),
                                     .mode = *options.run_tests},
                                    *options.test_results_path);
    }
}
