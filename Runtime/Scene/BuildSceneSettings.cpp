#include "pch.h"
#include "Scene/BuildSceneSettings.h"

#include <algorithm>
#include <format>

#include "Core/Log.h"
#include "Scene/SettingsFileWatcher.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr std::string_view LOG_CATEGORY = "Scene";

        std::string ToUtf8(const std::filesystem::path& path)
        {
            const std::u8string utf8 = path.generic_u8string();
            return std::string(utf8.begin(), utf8.end());
        }
    }

    std::filesystem::path GetBuildSceneListAssetPath(const std::filesystem::path& project_directory)
    {
        return project_directory / "Assets" / "Settings" / "EditorBuildSettings.asset";
    }

    std::string BuildSceneListReloader::Load(const std::filesystem::path& project_directory,
                                             Asset::BuildSceneList& list, std::string_view previous_error)
    {
        const std::filesystem::path path = GetBuildSceneListAssetPath(project_directory);
        std::error_code error;
        if (!std::filesystem::is_regular_file(path, error))
        {
            LogInfo(LOG_CATEGORY, "書き出すシーンの一覧が無い");
            list = {};
            return {};
        }
        auto loaded = Asset::LoadBuildSceneListFile(path);
        if (!loaded)
        {
            std::string message =
                std::format("書き出すシーンの一覧を読めない: {}: {}", ToUtf8(path), loaded.error().message);
            if (message != previous_error)
            {
                LogError(LOG_CATEGORY, message);
            }
            return message;
        }
        list = std::move(*loaded);
        LogInfo(LOG_CATEGORY,
                std::format("書き出すシーンの一覧: {}（全 {} 行、オン {} 行）", ToUtf8(path), list.scenes.size(),
                            std::ranges::count(list.scenes, true, &Asset::BuildScene::enabled)));
        return {};
    }

    Result<std::unique_ptr<BuildSceneListReloader>> BuildSceneListReloader::Create(
        const std::filesystem::path& project_directory, std::string last_error)
    {
        auto watcher = SettingsFileWatcher::Create(project_directory, GetBuildSceneListAssetPath(project_directory));
        if (!watcher)
        {
            return std::unexpected(watcher.error());
        }
        std::unique_ptr<BuildSceneListReloader> reloader(new BuildSceneListReloader());
        reloader->watcher = std::move(*watcher);
        reloader->project_directory = project_directory;
        reloader->last_error = std::move(last_error);
        return reloader;
    }

    BuildSceneListReloader::~BuildSceneListReloader() = default;

    bool BuildSceneListReloader::Update(Asset::BuildSceneList& list)
    {
        if (!this->watcher->TakeChanged())
        {
            return false;
        }
        this->last_error = Load(this->project_directory, list, this->last_error);
        return this->last_error.empty();
    }
}
