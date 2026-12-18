#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "Asset/InputManagerFile.h"
#include "Core/Result.h"

namespace SDEngine
{
    class FileWatcher;
}

namespace SDEngine::Scene
{
    // 入力の機能が使う軸の表。SystemContext::play_input の axis_settings で、システムから読める。
    struct InputAxisSettings
    {
        std::vector<Asset::InputAxis> axes = Asset::DefaultInputAxes();
    };

    // プロジェクトの入力の設定のファイル（Assets/Settings/InputManager.asset）。
    [[nodiscard]] std::filesystem::path GetInputManagerAssetPath(const std::filesystem::path& project_directory);

    // 入力の設定を読む。ファイルが無いときは既定の軸。読めないときも既定の軸にし、警告をログに出す
    // （壊れたファイルで再生を止めないため）。
    [[nodiscard]] InputAxisSettings LoadInputAxisSettings(const std::filesystem::path& project_directory);

    // エディタが入力の設定を保存したら、ファイルの変更で読み直す。エディタとの通信の形を増やさずに済むよう、
    // テクスチャの読み直しと同じくファイルを監視する。メインスレッドだけで使う。
    class InputAxisSettingsReloader
    {
      public:
        // project_directory/Assets を監視する（Settings はあとから作られることがあるため）。
        [[nodiscard]] static Result<std::unique_ptr<InputAxisSettingsReloader>> Create(
            const std::filesystem::path& project_directory);

        ~InputAxisSettingsReloader();
        InputAxisSettingsReloader(const InputAxisSettingsReloader&) = delete;
        InputAxisSettingsReloader& operator=(const InputAxisSettingsReloader&) = delete;

        // 毎フレーム呼ぶ。前に呼んだあとに入力の設定のファイルが変わっていれば、読み直して settings を入れ替え、true
        // を返す。 変更が無いフレームでは、ヒープを確保しない。
        bool Update(InputAxisSettings& settings);

      private:
        InputAxisSettingsReloader() = default;

        std::unique_ptr<FileWatcher> watcher;
        std::filesystem::path project_directory;
        std::string asset_key;
    };
}
