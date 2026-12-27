#pragma once

#include <filesystem>
#include <memory>
#include <string>

#include "Core/Result.h"

namespace SDEngine
{
    class FileWatcher;
}

namespace SDEngine::Scene
{
    // プロジェクトの設定のファイル 1 つの変更を見張る。エディタが設定を保存したら、ファイルの変更で読み直す。
    // エディタとの通信の形を増やさずに済むよう、テクスチャの読み直しと同じくファイルを監視する。
    // メインスレッドだけで使う。
    class SettingsFileWatcher
    {
      public:
        // project_directory/Assets を監視し（Settings はあとから作られることがあるため）、asset_path
        // のファイルだけを見る。
        [[nodiscard]] static Result<std::unique_ptr<SettingsFileWatcher>> Create(
            const std::filesystem::path& project_directory, const std::filesystem::path& asset_path);

        ~SettingsFileWatcher();
        SettingsFileWatcher(const SettingsFileWatcher&) = delete;
        SettingsFileWatcher& operator=(const SettingsFileWatcher&) = delete;

        // 毎フレーム呼ぶ。前に呼んだあとに、asset_path が作られた、変わった、消えたなら true。
        // Assets の下に変更が無いフレームでは、ヒープを確保しない。
        [[nodiscard]] bool TakeChanged();

      private:
        SettingsFileWatcher() = default;

        std::unique_ptr<FileWatcher> watcher;
        std::string asset_key;
    };
}
