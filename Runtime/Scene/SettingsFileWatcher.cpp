#include "pch.h"
#include "Scene/SettingsFileWatcher.h"

#include <span>

#include "Core/FileWatcher.h"
#include "Core/StringConversion.h"

namespace SDEngine::Scene
{
    Result<std::unique_ptr<SettingsFileWatcher>> SettingsFileWatcher::Create(
        const std::filesystem::path& project_directory, const std::filesystem::path& asset_path)
    {
        auto file_watcher = FileWatcher::Create(project_directory / "Assets");
        if (!file_watcher)
        {
            return std::unexpected(file_watcher.error());
        }
        std::unique_ptr<SettingsFileWatcher> settings_watcher(new SettingsFileWatcher());
        settings_watcher->watcher = std::move(*file_watcher);
        settings_watcher->asset_key = NormalizePathKey(ToUtf8(std::filesystem::absolute(asset_path).generic_wstring()));
        return settings_watcher;
    }

    SettingsFileWatcher::~SettingsFileWatcher() = default;

    bool SettingsFileWatcher::TakeChanged()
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
        return touched;
    }
}
