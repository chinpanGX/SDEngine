#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <vector>

#include <Windows.h>

#include <doctest/doctest.h>

#include "Core/Log.h"
#include "Runtime/ScriptAssemblyLoader.h"

namespace
{
    // 一時フォルダに作る、テスト用のプロジェクト。終わるときに消す。
    struct TemporaryProject
    {
        std::filesystem::path root;
        std::filesystem::path assemblies;

        explicit TemporaryProject(const char* name)
            : root(std::filesystem::temp_directory_path() /
                   std::format("sdengine-script-loader-{}-{}", name, GetCurrentProcessId())),
              assemblies(root / "Library" / "ScriptAssemblies")
        {
            std::filesystem::remove_all(this->root);
            std::filesystem::create_directories(this->assemblies);
        }

        ~TemporaryProject()
        {
            std::error_code error;
            std::filesystem::remove_all(this->root, error);
        }
    };

    // 呼び出しの間に出たエラーのログを集める。
    struct ErrorLogCapture
    {
        std::vector<std::string> messages;
        SDEngine::LogSinkHandle handle;

        ErrorLogCapture()
            : handle(SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                  if (entry.level == SDEngine::LogLevel::Error)
                  {
                      this->messages.push_back(entry.message);
                  }
              }))
        {
        }

        ~ErrorLogCapture()
        {
            SDEngine::RemoveLogSink(this->handle);
        }
    };

    std::filesystem::path GetModulePath(HMODULE module)
    {
        std::wstring buffer(MAX_PATH, L'\0');
        buffer.resize(GetModuleFileNameW(module, buffer.data(), static_cast<DWORD>(buffer.size())));
        return buffer;
    }
}

TEST_CASE("ScriptAssemblyLoader: ほかの DLL を参照する DLL は、参照する DLL が先に読まれ、どちらも写しから読まれる")
{
    const TemporaryProject project("order");
    // ビルドした DLL は、テストの exe の隣の ScriptLoadOrder/ にある。
    const std::filesystem::path fixtures = GetModulePath(nullptr).parent_path() / "ScriptLoadOrder";
    for (const char* name : {"ScriptLoadOrderA.dll", "ScriptLoadOrderB.dll"})
    {
        REQUIRE(std::filesystem::copy_file(fixtures / name, project.assemblies / name));
    }

    ErrorLogCapture errors;
    const std::vector<std::string> loaded = SDEngine::LoadScriptAssemblies(project.root);

    CHECK(errors.messages.empty());
    CHECK(loaded == std::vector<std::string>{"ScriptLoadOrderA.dll", "ScriptLoadOrderB.dll"});

    const HMODULE assembly_a = GetModuleHandleW(L"ScriptLoadOrderA.dll");
    const HMODULE assembly_b = GetModuleHandleW(L"ScriptLoadOrderB.dll");
    REQUIRE(assembly_a != nullptr);
    REQUIRE(assembly_b != nullptr);

    // A は、自分の初期化のときに B から値を読む。B の初期化が先に済んでいなければ、0 になる。
    using ValueFunction = uint32_t (*)();
    const auto value_seen_at_load =
        reinterpret_cast<ValueFunction>(GetProcAddress(assembly_a, "ScriptLoadOrderAValueSeenAtLoad"));
    REQUIRE(value_seen_at_load != nullptr);
    CHECK(value_seen_at_load() == GetCurrentProcessId());

    // 読んだのは写し。元の DLL は、読んでいる間も上書きできる。
    for (const HMODULE module : {assembly_a, assembly_b})
    {
        const std::filesystem::path module_path = GetModulePath(module);
        CAPTURE(module_path.string());
        CHECK_FALSE(std::filesystem::equivalent(module_path.parent_path(), project.assemblies));
        std::ofstream overwrite(project.assemblies / module_path.filename(), std::ios::binary | std::ios::trunc);
        overwrite << "overwritten";
        CHECK(overwrite.good());
    }

    // テストの実行と同じ順。ゲームの DLL を読んだあとに、それを参照するテスト用の DLL を読む。
    const std::filesystem::path tests = project.root / "Library" / "TestAssemblies";
    std::filesystem::create_directories(tests);
    REQUIRE(std::filesystem::copy_file(fixtures / "ScriptLoadOrderA.dll", tests / "ScriptLoadTests.dll"));
    CHECK(SDEngine::LoadScriptAssemblies(project.root, SDEngine::TEST_ASSEMBLIES_FOLDER) ==
          std::vector<std::string>{"ScriptLoadTests.dll"});
    CHECK(errors.messages.empty());

    const HMODULE test_assembly = GetModuleHandleW(L"ScriptLoadTests.dll");
    REQUIRE(test_assembly != nullptr);
    const auto value_seen_by_test =
        reinterpret_cast<ValueFunction>(GetProcAddress(test_assembly, "ScriptLoadOrderAValueSeenAtLoad"));
    REQUIRE(value_seen_by_test != nullptr);
    CHECK(value_seen_by_test() == GetCurrentProcessId());
    CHECK(GetModulePath(test_assembly).parent_path().filename() == "TestAssemblies");
    CHECK(std::filesystem::exists(GetModulePath(assembly_b)));
}

TEST_CASE("ScriptAssemblyLoader: TestAssemblies のフォルダは、選んだときだけ読む")
{
    const TemporaryProject project("tests-folder");
    const std::filesystem::path tests = project.root / "Library" / "TestAssemblies";
    std::filesystem::create_directories(tests);
    {
        // 読もうとしたことをエラーのログで見分けるため、壊れた DLL を置く。
        std::ofstream broken(tests / "ScriptLoadBrokenTests.dll", std::ios::binary);
        broken << "DLL ではない中身";
    }

    ErrorLogCapture errors;
    CHECK(SDEngine::LoadScriptAssemblies(project.root).empty());
    CHECK(errors.messages.empty());

    CHECK(SDEngine::LoadScriptAssemblies(project.root, SDEngine::TEST_ASSEMBLIES_FOLDER).empty());
    REQUIRE(errors.messages.size() == 1);
    CHECK(errors.messages[0].find("ScriptLoadBrokenTests.dll") != std::string::npos);
}

TEST_CASE("ScriptAssemblyLoader: 壊れた DLL は、エラーのログを 1 行出して飛ばす")
{
    const TemporaryProject project("broken");
    {
        std::ofstream broken(project.assemblies / "ScriptLoadBroken.dll", std::ios::binary);
        broken << "DLL ではない中身";
    }

    ErrorLogCapture errors;
    const std::vector<std::string> loaded = SDEngine::LoadScriptAssemblies(project.root);

    CHECK(loaded.empty());
    REQUIRE(errors.messages.size() == 1);
    CHECK(errors.messages[0].find("ScriptLoadBroken.dll") != std::string::npos);
    CHECK(GetModuleHandleW(L"ScriptLoadBroken.dll") == nullptr);
}

TEST_CASE("ScriptAssemblyLoader: スクリプトの DLL のフォルダが無いプロジェクトでは、何も読まず、エラーも出さない")
{
    const TemporaryProject project("empty");
    std::filesystem::remove_all(project.root / "Library");

    ErrorLogCapture errors;
    CHECK(SDEngine::LoadScriptAssemblies(project.root).empty());
    CHECK(errors.messages.empty());
}
