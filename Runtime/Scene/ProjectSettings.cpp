#include "pch.h"
#include "Scene/ProjectSettings.h"

#include <format>
#include <string>

#include "Core/Log.h"
#include "Core/StringConversion.h"
#include "Scene/SettingsFileWatcher.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr std::string_view LOG_CATEGORY = "Project";

        std::string GetFolderName(const std::filesystem::path& directory)
        {
            std::error_code error;
            const std::filesystem::path full = std::filesystem::absolute(directory, error);
            // 終わりに区切りがあると、filename は空になる。
            return ToUtf8((full.has_filename() ? full : full.parent_path()).filename().wstring());
        }

        Asset::ProjectSettings ReadSettings(const std::filesystem::path& path)
        {
            std::error_code error;
            if (!std::filesystem::is_regular_file(path, error))
            {
                LogInfo(LOG_CATEGORY, "プロジェクトの設定が無い。既定の値で動く");
                return {};
            }
            auto loaded = Asset::LoadProjectSettingsFile(path);
            if (!loaded)
            {
                LogWarning(LOG_CATEGORY, std::format("プロジェクトの設定を読めない（既定の値で動く）: {} {}",
                                                     ToUtf8(path.generic_wstring()), loaded.error().message));
                return {};
            }
            return std::move(*loaded);
        }
    }

    std::filesystem::path GetProjectSettingsAssetPath(const std::filesystem::path& project_directory)
    {
        return project_directory / "Assets" / "Settings" / "ProjectSettings.asset";
    }

    Asset::ProjectSettings LoadProjectSettings(const std::filesystem::path& project_directory)
    {
        Asset::ProjectSettings settings = ReadSettings(GetProjectSettingsAssetPath(project_directory));
        if (settings.product_name.empty())
        {
            settings.product_name = GetFolderName(project_directory);
        }
        return settings;
    }

    Result<std::unique_ptr<ProjectSettingsReloader>> ProjectSettingsReloader::Create(
        const std::filesystem::path& project_directory)
    {
        auto watcher = SettingsFileWatcher::Create(project_directory, GetProjectSettingsAssetPath(project_directory));
        if (!watcher)
        {
            return std::unexpected(watcher.error());
        }
        std::unique_ptr<ProjectSettingsReloader> reloader(new ProjectSettingsReloader());
        reloader->watcher = std::move(*watcher);
        reloader->project_directory = project_directory;
        return reloader;
    }

    ProjectSettingsReloader::~ProjectSettingsReloader() = default;

    std::optional<Asset::ProjectSettings> ProjectSettingsReloader::Update()
    {
        if (!this->watcher->TakeChanged())
        {
            return std::nullopt;
        }
        return LoadProjectSettings(this->project_directory);
    }
}
