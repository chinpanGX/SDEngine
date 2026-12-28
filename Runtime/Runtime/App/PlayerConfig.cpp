#include "Runtime/App/PlayerConfig.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <system_error>
#include <utility>

#include <nlohmann/json.hpp>

#include "Core/Log.h"

namespace SDEngine::App
{
    namespace
    {
        std::string ToUtf8(const std::filesystem::path& path)
        {
            const std::u8string utf8 = path.generic_u8string();
            return std::string(utf8.begin(), utf8.end());
        }

        // 絶対パスを通すと、配ったフォルダの外のファイルを読む。
        bool IsRelativePath(const nlohmann::json& value)
        {
            if (!value.is_string())
            {
                return false;
            }
            const auto& text = value.get_ref<const std::string&>();
            return !text.empty() && !std::filesystem::path(std::u8string(text.begin(), text.end())).has_root_path();
        }
    } // namespace

    Result<PlayerConfig, std::string> LoadPlayerConfig(const std::filesystem::path& file)
    {
        std::ifstream stream(file, std::ios::binary);
        if (!stream)
        {
            return std::unexpected(std::format("player.json を開けない: {}", ToUtf8(file)));
        }
        // 例外を使わない読み方。読めないときは、discarded の値が返る。
        const nlohmann::json document = nlohmann::json::parse(stream, nullptr, false);
        if (document.is_discarded())
        {
            return std::unexpected(std::format("player.json を JSON として読めない: {}", ToUtf8(file)));
        }
        const auto start_scene = document.is_object() ? document.find("startScene") : document.end();
        if (start_scene == document.end() || !IsRelativePath(*start_scene))
        {
            return std::unexpected(std::format("player.json の startScene が相対パスの文字列でない: {}", ToUtf8(file)));
        }
        PlayerConfig config{.start_scene = start_scene->get<std::string>()};
        if (const auto scenes = document.find("scenes"); scenes != document.end())
        {
            if (!scenes->is_array() || !std::ranges::all_of(*scenes, IsRelativePath))
            {
                return std::unexpected(
                    std::format("player.json の scenes が相対パスの文字列の配列でない: {}", ToUtf8(file)));
            }
            config.scenes = scenes->get<std::vector<std::string>>();
        }
        const std::pair<const char*, std::string*> items[] = {
            {"companyName", &config.settings.company_name},
            {"productName", &config.settings.product_name},
            {"version", &config.settings.version},
        };
        for (const auto& [key, value] : items)
        {
            const auto item = document.find(key);
            if (item == document.end())
            {
                continue;
            }
            if (!item->is_string())
            {
                return std::unexpected(std::format("player.json の {} が文字列でない: {}", key, ToUtf8(file)));
            }
            if (auto text = item->get<std::string>(); !text.empty())
            {
                *value = std::move(text);
            }
        }
        if (config.settings.product_name.empty())
        {
            std::error_code error;
            config.settings.product_name = ToUtf8(std::filesystem::absolute(file, error).parent_path().filename());
        }
        return config;
    }

    Asset::BuildSceneList ToBuildSceneList(const PlayerConfig& config)
    {
        Asset::BuildSceneList list;
        for (const std::string& path : config.scenes)
        {
            list.scenes.push_back({.path = path});
        }
        return list;
    }

    bool AllowsPlayer(const CommandLineOptions& options)
    {
        return !options.print_environment && options.emit_protocol_directory.empty() &&
               !options.emit_script_schema_path && !options.dump_debug_overlay_path && !options.visual_item &&
               !options.scene && !options.editor_endpoint && !options.gltf_path && !options.run_tests;
    }

    std::optional<std::filesystem::path> FindPlayerDirectory(const CommandLineOptions& options,
                                                             const std::filesystem::path& executable_directory)
    {
        std::error_code error;
        if (!AllowsPlayer(options) || !std::filesystem::exists(executable_directory / "player.json", error))
        {
            return std::nullopt;
        }
        return executable_directory;
    }

    std::optional<std::filesystem::path> ApplyPlayerDirectory(CommandLineOptions& options,
                                                              const std::filesystem::path& executable_directory)
    {
        auto player_directory = FindPlayerDirectory(options, executable_directory);
        if (player_directory)
        {
            if (options.project_dir)
            {
                LogWarning("プレイヤーでは --project-dir を使わない");
            }
            options.project_dir = *player_directory;
            if (!options.shader_dir)
            {
                options.shader_dir = *player_directory / "Shaders";
            }
        }
        return player_directory;
    }
} // namespace SDEngine::App
