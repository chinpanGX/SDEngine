#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Common/TemporaryDirectory.h"
#include "Runtime/App/PlayerConfig.h"
#include "Runtime/CommandLine.h"

namespace
{
    using SDEngine::CommandLineOptions;
    using SDEngine::App::AllowsPlayer;
    using SDEngine::App::FindPlayerDirectory;
    using SDEngine::App::LoadPlayerConfig;

    std::filesystem::path WritePlayerJson(const std::filesystem::path& directory, std::string_view content)
    {
        const std::filesystem::path file = directory / "player.json";
        std::ofstream(file, std::ios::binary) << content;
        return file;
    }

    CommandLineOptions Parse(std::vector<std::string_view> arguments)
    {
        const auto options = SDEngine::ParseCommandLine(arguments);
        REQUIRE(options.has_value());
        return *options;
    }

    // 失敗して、理由に expected を含むか。
    bool FailsWith(const std::filesystem::path& file, std::string_view expected)
    {
        const auto config = LoadPlayerConfig(file);
        return !config.has_value() && config.error().find(expected) != std::string::npos;
    }
}

TEST_CASE("player.json の startScene を返す")
{
    const SDEngine::Tests::TemporaryDirectory directory;
    const auto config =
        LoadPlayerConfig(WritePlayerJson(directory.GetPath(), R"({"startScene": "Assets/Scenes/main.scene"})"));
    REQUIRE(config.has_value());
    CHECK(config->start_scene == "Assets/Scenes/main.scene");
}

TEST_CASE("player.json の日本語のパスを、そのまま返す")
{
    const SDEngine::Tests::TemporaryDirectory directory;
    const auto config =
        LoadPlayerConfig(WritePlayerJson(directory.GetPath(), R"({"startScene": "Assets/シーン/最初.scene"})"));
    REQUIRE(config.has_value());
    CHECK(config->start_scene == "Assets/シーン/最初.scene");
}

TEST_CASE("壊れた JSON は失敗")
{
    const SDEngine::Tests::TemporaryDirectory directory;
    CHECK(FailsWith(WritePlayerJson(directory.GetPath(), R"({"startScene": )"), "JSON として読めない"));
}

TEST_CASE("startScene の無い player.json は失敗")
{
    const SDEngine::Tests::TemporaryDirectory directory;
    CHECK(FailsWith(WritePlayerJson(directory.GetPath(), "{}"), "startScene"));
}

TEST_CASE("startScene が相対パスの文字列でなければ失敗")
{
    const SDEngine::Tests::TemporaryDirectory directory;
    for (const std::string_view content :
         {R"({"startScene": 1})", R"({"startScene": ""})", R"({"startScene": "C:/a.scene"})", "[]"})
    {
        CAPTURE(content);
        CHECK(FailsWith(WritePlayerJson(directory.GetPath(), content), "startScene"));
    }
}

TEST_CASE("player.json の scenes を、書いた順に返す")
{
    const SDEngine::Tests::TemporaryDirectory directory;
    const auto config = LoadPlayerConfig(WritePlayerJson(
        directory.GetPath(),
        R"({"startScene": "Assets/b.scene", "scenes": ["Assets/c.scene", "Assets/b.scene", "Assets/シーン/最初.scene"]})"));
    REQUIRE(config.has_value());
    CHECK(config->scenes == std::vector<std::string>{"Assets/c.scene", "Assets/b.scene", "Assets/シーン/最初.scene"});
    const auto third = SDEngine::App::ToBuildSceneList(*config).FindByIndex(2);
    REQUIRE(third.has_value());
    CHECK(third->path == "Assets/シーン/最初.scene");
}

TEST_CASE("scenes の無い player.json は、空の一覧")
{
    const SDEngine::Tests::TemporaryDirectory directory;
    const auto config = LoadPlayerConfig(WritePlayerJson(directory.GetPath(), R"({"startScene": "Assets/a.scene"})"));
    REQUIRE(config.has_value());
    CHECK(config->scenes.empty());
}

TEST_CASE("scenes が相対パスの文字列の配列でなければ失敗")
{
    const SDEngine::Tests::TemporaryDirectory directory;
    for (const std::string_view scenes :
         {R"("a.scene")", "1", "null", "{}", "[1]", R"([""])", R"(["C:/a.scene"])", R"(["Assets/a.scene", 1])"})
    {
        CAPTURE(scenes);
        const std::string content = std::string(R"({"startScene": "Assets/a.scene", "scenes": )") + std::string(scenes);
        CHECK(FailsWith(WritePlayerJson(directory.GetPath(), content + "}"), "scenes"));
    }
}

TEST_CASE("player.json が無ければ、読み取りは失敗")
{
    const SDEngine::Tests::TemporaryDirectory directory;
    CHECK(FailsWith(directory.GetPath() / "player.json", "開けない"));
}

TEST_CASE("実行の種類を決める引数が無ければ、プレイヤーになれる")
{
    CHECK(AllowsPlayer(Parse({})));
    CHECK(AllowsPlayer(Parse({"--frames", "30"})));
    CHECK(AllowsPlayer(Parse({"--project-dir", "C:/Game"})));
}

TEST_CASE("実行の種類を決める引数があれば、プレイヤーにならない")
{
    const auto with = [](auto set) {
        CommandLineOptions options;
        set(options);
        return options;
    };
    CHECK_FALSE(AllowsPlayer(with([](CommandLineOptions& options) { options.print_environment = true; })));
    CHECK_FALSE(AllowsPlayer(with([](CommandLineOptions& options) { options.emit_protocol_directory = "out"; })));
    CHECK_FALSE(AllowsPlayer(with([](CommandLineOptions& options) { options.emit_script_schema_path = "a.json"; })));
    CHECK_FALSE(AllowsPlayer(with([](CommandLineOptions& options) { options.dump_debug_overlay_path = "a.json"; })));
    CHECK_FALSE(AllowsPlayer(with([](CommandLineOptions& options) { options.visual_item = "item"; })));
    CHECK_FALSE(AllowsPlayer(with([](CommandLineOptions& options) { options.scene = "triangle"; })));
    CHECK_FALSE(AllowsPlayer(with([](CommandLineOptions& options) { options.editor_endpoint.emplace(); })));
    CHECK_FALSE(AllowsPlayer(with([](CommandLineOptions& options) { options.gltf_path = "a.gltf"; })));
    CHECK_FALSE(
        AllowsPlayer(with([](CommandLineOptions& options) { options.run_tests = SDEngine::ScriptTestMode::Edit; })));
}

TEST_CASE("player.json のあるフォルダだけをプレイヤーの根にする")
{
    const SDEngine::Tests::TemporaryDirectory with_config;
    WritePlayerJson(with_config.GetPath(), R"({"startScene": "Assets/Scenes/main.scene"})");
    const SDEngine::Tests::TemporaryDirectory without_config;
    const SDEngine::Tests::TemporaryDirectory with_broken_config;
    WritePlayerJson(with_broken_config.GetPath(), "{");

    CHECK(FindPlayerDirectory(Parse({"--frames", "30"}), with_config.GetPath()) == with_config.GetPath());
    CHECK_FALSE(FindPlayerDirectory(Parse({}), without_config.GetPath()).has_value());
    CHECK_FALSE(FindPlayerDirectory(Parse({"--editor", "127.0.0.1:1"}), with_config.GetPath()).has_value());
    // 読めない player.json を「無い」と同じに扱うと、今までの起動に進んで、失敗に気づけない。
    CHECK(FindPlayerDirectory(Parse({}), with_broken_config.GetPath()) == with_broken_config.GetPath());
}

TEST_CASE("player.json の会社名、製品名、版を返す")
{
    const SDEngine::Tests::TemporaryDirectory directory;
    const std::filesystem::path game = directory.GetPath() / "MyGame";
    std::filesystem::create_directories(game);
    const SDEngine::Asset::ProjectSettings defaults{.product_name = "MyGame"};

    const auto written = LoadPlayerConfig(WritePlayerJson(
        game,
        R"({"startScene": "Assets/a.scene", "companyName": "会社", "productName": "ゲーム", "version": "1.2.3"})"));
    REQUIRE(written.has_value());
    CHECK(written->settings.company_name == "会社");
    CHECK(written->settings.product_name == "ゲーム");
    CHECK(written->settings.version == "1.2.3");

    const auto missing = LoadPlayerConfig(WritePlayerJson(game, R"({"startScene": "Assets/a.scene"})"));
    REQUIRE(missing.has_value());
    CHECK(missing->settings == defaults);

    const auto empty = LoadPlayerConfig(WritePlayerJson(
        game, R"({"startScene": "Assets/a.scene", "companyName": "", "productName": "", "version": ""})"));
    REQUIRE(empty.has_value());
    CHECK(empty->settings == defaults);

    for (const std::string key : {"companyName", "productName", "version"})
    {
        CAPTURE(key);
        CHECK(FailsWith(WritePlayerJson(game, R"({"startScene": "Assets/a.scene", ")" + key + R"(": 1})"), key));
    }
}
