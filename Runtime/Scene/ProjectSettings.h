#pragma once

#include <filesystem>
#include <memory>
#include <optional>

#include "Asset/ProjectSettingsFile.h"
#include "Core/Result.h"

namespace SDEngine::Scene
{
    class SettingsFileWatcher;

    // プロジェクトの会社名、製品名、版のファイル（Assets/Settings/ProjectSettings.asset）。
    [[nodiscard]] std::filesystem::path GetProjectSettingsAssetPath(const std::filesystem::path& project_directory);

    // 会社名、製品名、版を読む。ファイルが無いときは既定の値。読めないときも既定の値にし、理由を警告でログに出す
    // （壊れたファイルで再生を止めないため）。製品名が空なら、プロジェクトのフォルダの名前を入れる。
    [[nodiscard]] Asset::ProjectSettings LoadProjectSettings(const std::filesystem::path& project_directory);

    // エディタがアセットを保存したら、ファイルの変更で読み直す。メインスレッドだけで使う。
    class ProjectSettingsReloader
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<ProjectSettingsReloader>> Create(
            const std::filesystem::path& project_directory);

        ~ProjectSettingsReloader();
        ProjectSettingsReloader(const ProjectSettingsReloader&) = delete;
        ProjectSettingsReloader& operator=(const ProjectSettingsReloader&) = delete;

        // 毎フレーム呼ぶ。前に呼んだあとにファイルが変わっていれば、LoadProjectSettings の値。変わっていなければ空。
        // 変更が無いフレームでは、ヒープを確保しない。
        [[nodiscard]] std::optional<Asset::ProjectSettings> Update();

      private:
        ProjectSettingsReloader() = default;

        std::unique_ptr<SettingsFileWatcher> watcher;
        std::filesystem::path project_directory;
    };
}
