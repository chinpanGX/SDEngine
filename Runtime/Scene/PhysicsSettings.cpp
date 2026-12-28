#include "pch.h"
#include "Scene/PhysicsSettings.h"

#include <format>
#include <string>

#include "Core/Log.h"
#include "Core/StringConversion.h"
#include "Scene/SettingsFileWatcher.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr std::string_view LOG_CATEGORY = "Physics";
    }

    std::filesystem::path GetPhysicsManagerAssetPath(const std::filesystem::path& project_directory)
    {
        return project_directory / "Assets" / "Settings" / "PhysicsManager.asset";
    }

    Asset::PhysicsManagerSettings LoadPhysicsSettings(const std::filesystem::path& project_directory)
    {
        const std::filesystem::path path = GetPhysicsManagerAssetPath(project_directory);
        std::error_code error;
        if (!std::filesystem::is_regular_file(path, error))
        {
            LogInfo(LOG_CATEGORY, "物理の設定が無い。既定の値で動く");
            return {};
        }
        auto loaded = Asset::LoadPhysicsManagerFile(path);
        if (!loaded)
        {
            LogWarning(LOG_CATEGORY, std::format("物理の設定を読めない（既定の値で動く）: {} {}",
                                                 ToUtf8(path.generic_wstring()), loaded.error().message));
            return {};
        }
        LogInfo(LOG_CATEGORY,
                std::format("物理の設定: {}（刻み {}）", ToUtf8(path.generic_wstring()), loaded->fixed_timestep));
        return std::move(*loaded);
    }

    Result<std::unique_ptr<PhysicsSettingsReloader>> PhysicsSettingsReloader::Create(
        const std::filesystem::path& project_directory)
    {
        auto watcher = SettingsFileWatcher::Create(project_directory, GetPhysicsManagerAssetPath(project_directory));
        if (!watcher)
        {
            return std::unexpected(watcher.error());
        }
        std::unique_ptr<PhysicsSettingsReloader> reloader(new PhysicsSettingsReloader());
        reloader->watcher = std::move(*watcher);
        reloader->project_directory = project_directory;
        return reloader;
    }

    PhysicsSettingsReloader::~PhysicsSettingsReloader() = default;

    std::optional<Asset::PhysicsManagerSettings> PhysicsSettingsReloader::Update()
    {
        if (!this->watcher->TakeChanged())
        {
            return std::nullopt;
        }
        return LoadPhysicsSettings(this->project_directory);
    }
}
