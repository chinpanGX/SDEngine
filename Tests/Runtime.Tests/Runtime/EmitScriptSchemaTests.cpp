#include <algorithm>
#include <filesystem>
#include <fstream>
#include <ostream>
#include <string>
#include <vector>

#include <Windows.h>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/ChildProcess.h"
#include "Common/TestFiles.h"

namespace
{
    std::filesystem::path TestExeDirectory()
    {
        std::wstring buffer(MAX_PATH, L'\0');
        buffer.resize(GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size())));
        return std::filesystem::path(buffer).parent_path();
    }
}

TEST_CASE("--emit-script-schema writes only the types registered by the project's script DLLs")
{
    const std::filesystem::path runtime_exe = SDEngine::Tests::RuntimeExePath();
    REQUIRE_MESSAGE(std::filesystem::exists(runtime_exe),
                    "Runtime.exe がまだビルドされていない: " << runtime_exe.string());

    const std::filesystem::path project = SDEngine::Tests::MakeTemporaryDirectory();
    const std::filesystem::path assemblies = project / "Library" / "ScriptAssemblies";
    std::filesystem::create_directories(assemblies);
    REQUIRE(std::filesystem::copy_file(TestExeDirectory() / "ScriptFixture.dll", assemblies / "ScriptFixture.dll"));

    const std::filesystem::path schema_path = assemblies / "schema.json";
    const std::vector<std::string> arguments = {"--project-dir", project.string(), "--emit-script-schema",
                                                schema_path.string()};
    const auto result = SDEngine::Tests::RunChildProcess(runtime_exe, arguments);
    INFO(result.output);
    REQUIRE(result.exit_code == 0);

    const auto schema = nlohmann::json::parse(SDEngine::Tests::ReadAllBytes(schema_path));
    CHECK(schema["schemaHash"].get<std::string>().size() == 16);
    // 組み込みの型は、エディタの schema.json にある。プロジェクトの側には書かない。
    REQUIRE(schema["components"].size() == 1);
    const auto& component = schema["components"][0];
    CHECK(component["type"] == "FixtureComponent");
    std::vector<std::string> fields;
    for (const auto& field : component["fields"])
    {
        fields.push_back(field["name"].get<std::string>());
    }
    CHECK(fields == std::vector<std::string>{"speed", "count", "label"});
    CHECK(schema["volumeOverrides"].empty());
    CHECK(schema["enums"].empty());
    CHECK(schema["structs"].empty());
    CHECK_FALSE(schema.contains("builtinAssets"));

    std::filesystem::remove_all(project);
}

TEST_CASE("--emit-script-schema fails without writing when a script DLL cannot be loaded")
{
    const std::filesystem::path runtime_exe = SDEngine::Tests::RuntimeExePath();
    REQUIRE_MESSAGE(std::filesystem::exists(runtime_exe),
                    "Runtime.exe がまだビルドされていない: " << runtime_exe.string());

    const std::filesystem::path project = SDEngine::Tests::MakeTemporaryDirectory();
    const std::filesystem::path assemblies = project / "Library" / "ScriptAssemblies";
    std::filesystem::create_directories(assemblies);
    REQUIRE(std::filesystem::copy_file(TestExeDirectory() / "ScriptFixture.dll", assemblies / "ScriptFixture.dll"));
    // 読める DLL と並べる。読めた分だけで書いて成功にしないことを確かめるため。
    std::ofstream(assemblies / "Broken.dll") << "not a DLL";

    const std::filesystem::path schema_path = assemblies / "schema.json";
    const std::vector<std::string> arguments = {"--project-dir", project.string(), "--emit-script-schema",
                                                schema_path.string()};
    const auto result = SDEngine::Tests::RunChildProcess(runtime_exe, arguments);
    INFO(result.output);
    CHECK(result.exit_code == 1);
    CHECK(result.output.find("Broken.dll") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(schema_path));

    std::filesystem::remove_all(project);
}

TEST_CASE("--emit-script-schema without script DLLs writes an empty schema")
{
    const std::filesystem::path runtime_exe = SDEngine::Tests::RuntimeExePath();
    REQUIRE_MESSAGE(std::filesystem::exists(runtime_exe),
                    "Runtime.exe がまだビルドされていない: " << runtime_exe.string());

    const std::filesystem::path project = SDEngine::Tests::MakeTemporaryDirectory();
    const std::filesystem::path schema_path = project / "Library" / "ScriptAssemblies" / "schema.json";
    const std::vector<std::string> arguments = {"--project-dir", project.string(), "--emit-script-schema",
                                                schema_path.string()};
    const auto result = SDEngine::Tests::RunChildProcess(runtime_exe, arguments);
    INFO(result.output);
    REQUIRE(result.exit_code == 0);

    const auto schema = nlohmann::json::parse(SDEngine::Tests::ReadAllBytes(schema_path));
    CHECK(schema["components"].empty());

    std::filesystem::remove_all(project);
}
