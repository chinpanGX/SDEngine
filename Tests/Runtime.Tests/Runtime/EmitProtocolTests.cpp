#include <ostream>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/ChildProcess.h"
#include "Common/TestFiles.h"

namespace
{
    // 違ったときに、直し方を失敗のメッセージに出す（D-EDT-20）。
    constexpr const char* UPDATE_HINT =
        "リポジトリの protocol.json / schema.json が、Runtime.exe --emit-protocol の今の出力と違う。"
        "Tools/sd.ps1 protocol を実行して、書き直したファイルをコミットする（D-EDT-20）";
}

// 受け入れ条件 4（FR-EDT-02）
TEST_CASE("the committed protocol.json and schema.json equal the current --emit-protocol output")
{
    const std::filesystem::path runtime_exe = SDEngine::Tests::RuntimeExePath();
    REQUIRE_MESSAGE(std::filesystem::exists(runtime_exe),
                    "Runtime.exe がまだビルドされていない: " << runtime_exe.string());

    const std::filesystem::path output_dir = SDEngine::Tests::MakeTemporaryDirectory();
    const std::vector<std::string> arguments = {"--emit-protocol", output_dir.string()};
    const auto result = SDEngine::Tests::RunChildProcess(runtime_exe, arguments);
    INFO(result.output);
    REQUIRE(result.exit_code == 0);

    const std::filesystem::path committed = SDEngine::Tests::FindRepositoryRoot() / "Editor/Editor.Core/Protocol";
    const std::string emitted_protocol = SDEngine::Tests::ReadAllBytes(output_dir / "protocol.json");
    const std::string emitted_schema = SDEngine::Tests::ReadAllBytes(output_dir / "schema.json");
    REQUIRE_FALSE(emitted_protocol.empty());
    REQUIRE_FALSE(emitted_schema.empty());
    CHECK_MESSAGE(emitted_protocol == SDEngine::Tests::ReadAllBytes(committed / "protocol.json"), UPDATE_HINT);
    CHECK_MESSAGE(emitted_schema == SDEngine::Tests::ReadAllBytes(committed / "schema.json"), UPDATE_HINT);

    std::filesystem::remove_all(output_dir);
}

TEST_CASE("--emit-protocol writes two parsable files that carry their hashes, and creates the folder")
{
    const std::filesystem::path runtime_exe = SDEngine::Tests::RuntimeExePath();
    REQUIRE_MESSAGE(std::filesystem::exists(runtime_exe),
                    "Runtime.exe がまだビルドされていない: " << runtime_exe.string());

    const std::filesystem::path output_dir = SDEngine::Tests::MakeTemporaryDirectory() / "nested";
    const std::vector<std::string> arguments = {"--emit-protocol", output_dir.string()};
    const auto result = SDEngine::Tests::RunChildProcess(runtime_exe, arguments);
    INFO(result.output);
    REQUIRE(result.exit_code == 0);

    const auto protocol = nlohmann::json::parse(SDEngine::Tests::ReadAllBytes(output_dir / "protocol.json"));
    const auto schema = nlohmann::json::parse(SDEngine::Tests::ReadAllBytes(output_dir / "schema.json"));
    CHECK(protocol["protocolHash"].get<std::string>().size() == 16);
    CHECK(schema["schemaHash"].get<std::string>().size() == 16);

    std::filesystem::remove_all(output_dir.parent_path());
}

TEST_CASE("--emit-protocol without a folder is a usage error (exit code 2)")
{
    const std::filesystem::path runtime_exe = SDEngine::Tests::RuntimeExePath();
    REQUIRE_MESSAGE(std::filesystem::exists(runtime_exe),
                    "Runtime.exe がまだビルドされていない: " << runtime_exe.string());

    const std::vector<std::string> arguments = {"--emit-protocol"};
    const auto result = SDEngine::Tests::RunChildProcess(runtime_exe, arguments);
    CHECK(result.exit_code == 2);
}
