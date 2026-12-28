#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "Asset/BuildSceneListFile.h"
#include "Asset/ProjectSettingsFile.h"
#include "Core/Result.h"
#include "Runtime/CommandLine.h"

namespace SDEngine::App
{
    // 配るゲームのフォルダに置く player.json の中身。
    struct PlayerConfig
    {
        // Runtime.exe のフォルダからの相対パス（UTF-8）。
        std::string start_scene;
        // 書き出すシーンの一覧。並びが番号になる。player.json に scenes が無ければ空。
        // Runtime.exe のフォルダからの相対パス（UTF-8）。
        std::vector<std::string> scenes;
        // 無い項目と空の項目は既定の値。製品名の既定の値は、player.json のあるフォルダの名前。
        Asset::ProjectSettings settings;
    };

    // SceneManager に渡す一覧。どの行もオンで、guid は空。
    [[nodiscard]] Asset::BuildSceneList ToBuildSceneList(const PlayerConfig& config);

    // 失敗の理由（日本語）を返す。ログは書かない（呼び出し側が書く）。
    // start_scene のファイルがあるかは見ない（シーンを読む側が確かめる）。
    [[nodiscard]] Result<PlayerConfig, std::string> LoadPlayerConfig(const std::filesystem::path& file);

    // 実行の種類を決める引数（--scene、--editor、--gltf など）が、1 つも無いか。
    // --frames や --debug-layer のような、動き方だけを変える引数は、付いていてもよい。
    [[nodiscard]] bool AllowsPlayer(const CommandLineOptions& options);

    // プレイヤーとして動くなら executable_directory、動かないなら空。
    // player.json が読めるかは見ない。「無い」（今までの起動に進む）と「あるが読めない」（失敗で終える）を
    // 分けるため、ファイルがあるかだけで決める。
    [[nodiscard]] std::optional<std::filesystem::path> FindPlayerDirectory(
        const CommandLineOptions& options, const std::filesystem::path& executable_directory);

    // FindPlayerDirectory と同じ値を返す。プレイヤーとして動くなら、options の project_dir を
    // executable_directory に、shader_dir（指定が無いとき）をその Shaders に書き換える。
    // 開発機でも、リポジトリの Assets/ やシェーダを読まないようにするため。
    std::optional<std::filesystem::path> ApplyPlayerDirectory(CommandLineOptions& options,
                                                              const std::filesystem::path& executable_directory);
} // namespace SDEngine::App
