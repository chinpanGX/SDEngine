#pragma once

#include <filesystem>
#include <memory>
#include <optional>

#include "Asset/PhysicsManagerFile.h"
#include "Core/Result.h"

namespace SDEngine::Scene
{
    class SettingsFileWatcher;

    // プロジェクトの物理の設定のファイル（Assets/Settings/PhysicsManager.asset）。
    [[nodiscard]] std::filesystem::path GetPhysicsManagerAssetPath(const std::filesystem::path& project_directory);

    // 物理の設定を読む。ファイルが無いときは既定の値。読めないときも既定の値にし、理由を警告でログに出す
    // （壊れたファイルで再生を止めないため）。
    [[nodiscard]] Asset::PhysicsManagerSettings LoadPhysicsSettings(const std::filesystem::path& project_directory);

    // エディタが物理の設定を保存したら、ファイルの変更で読み直す。メインスレッドだけで使う。
    class PhysicsSettingsReloader
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<PhysicsSettingsReloader>> Create(
            const std::filesystem::path& project_directory);

        ~PhysicsSettingsReloader();
        PhysicsSettingsReloader(const PhysicsSettingsReloader&) = delete;
        PhysicsSettingsReloader& operator=(const PhysicsSettingsReloader&) = delete;

        // 毎フレーム呼ぶ。前に呼んだあとに物理の設定のファイルが変わっていれば、読み直した値。変わっていなければ空。
        // 変更が無いフレームでは、ヒープを確保しない。
        [[nodiscard]] std::optional<Asset::PhysicsManagerSettings> Update();

      private:
        PhysicsSettingsReloader() = default;

        std::unique_ptr<SettingsFileWatcher> watcher;
        std::filesystem::path project_directory;
    };
}
