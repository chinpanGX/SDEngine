#include "pch.h"
#include "Scene/InputAxisSettings.h"

#include <format>
#include <span>
#include <string>

#include "Core/FileWatcher.h"
#include "Core/Log.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr std::string_view LOG_CATEGORY = "Input";

        std::string ToUtf8(const std::filesystem::path& path)
        {
            const std::u8string utf8 = path.generic_u8string();
            return std::string(utf8.begin(), utf8.end());
        }
    }

    std::filesystem::path GetInputManagerAssetPath(const std::filesystem::path& project_directory)
    {
        return project_directory / "Assets" / "Settings" / "InputManager.asset";
    }

    InputAxisSettings LoadInputAxisSettings(const std::filesystem::path& project_directory)
    {
        const std::filesystem::path path = GetInputManagerAssetPath(project_directory);
        std::error_code error;
        if (!std::filesystem::is_regular_file(path, error))
        {
            LogInfo(LOG_CATEGORY, "入力の設定が無い。既定の軸で動く");
            return {};
        }
        auto loaded = Asset::LoadInputManagerFile(path);
        if (!loaded)
        {
            LogWarning(LOG_CATEGORY, std::format("入力の設定を読めない（既定の軸で動く）: {} {}", ToUtf8(path),
                                                 loaded.error().message));
            return {};
        }
        LogInfo(LOG_CATEGORY, std::format("入力の設定: {}（軸 {} 個）", ToUtf8(path), loaded->size()));
        return InputAxisSettings{.axes = std::move(*loaded)};
    }

    Result<std::unique_ptr<InputAxisSettingsReloader>> InputAxisSettingsReloader::Create(
        const std::filesystem::path& project_directory)
    {
        auto watcher = FileWatcher::Create(project_directory / "Assets");
        if (!watcher)
        {
            return std::unexpected(watcher.error());
        }
        std::unique_ptr<InputAxisSettingsReloader> reloader(new InputAxisSettingsReloader());
        reloader->watcher = std::move(*watcher);
        reloader->project_directory = project_directory;
        reloader->asset_key =
            NormalizePathKey(ToUtf8(std::filesystem::absolute(GetInputManagerAssetPath(project_directory))));
        return reloader;
    }

    InputAxisSettingsReloader::~InputAxisSettingsReloader() = default;

    bool InputAxisSettingsReloader::Update(InputAxisSettings& settings)
    {
        const std::span<const std::string> changed = this->watcher->TakeChangedPaths();
        const std::span<const std::string> removed = this->watcher->TakeRemovedPaths();
        bool touched = false;
        for (const std::span<const std::string> paths : {changed, removed})
        {
            for (const std::string& path : paths)
            {
                touched = touched || NormalizePathKey(path) == this->asset_key;
            }
        }
        if (!touched)
        {
            return false;
        }
        settings = LoadInputAxisSettings(this->project_directory);
        return true;
    }
}
