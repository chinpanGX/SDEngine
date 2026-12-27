#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

#include "Asset/BuildSceneListFile.h"
#include "Core/Result.h"

namespace SDEngine::Scene
{
    class SettingsFileWatcher;

    // プロジェクトの書き出すシーンの一覧のファイル（Assets/Settings/EditorBuildSettings.asset）。
    [[nodiscard]] std::filesystem::path GetBuildSceneListAssetPath(const std::filesystem::path& project_directory);

    // エディタが書き出すシーンの一覧を保存したら、ファイルの変更で読み直す。メインスレッドだけで使う。
    class BuildSceneListReloader
    {
      public:
        // ファイルを今すぐ読む。起動のときに 1 回呼ぶ。監視しない実行では、これだけを使う。
        // 無ければ空の一覧にする。読めなければエラーをログに出し、list を変えない。previous_error
        // と同じ文なら、ログに出さない（1 回の保存で監視の知らせが 2 回来ても、エラーを 1 回にするため）。
        // 返すのは、読めなかったときのエラーの文。読めたときと、ファイルが無いときは空。
        static std::string Load(const std::filesystem::path& project_directory, Asset::BuildSceneList& list,
                                std::string_view previous_error = {});

        // last_error には、起動のときの Load の返り値を渡す。
        [[nodiscard]] static Result<std::unique_ptr<BuildSceneListReloader>> Create(
            const std::filesystem::path& project_directory, std::string last_error = {});

        ~BuildSceneListReloader();
        BuildSceneListReloader(const BuildSceneListReloader&) = delete;
        BuildSceneListReloader& operator=(const BuildSceneListReloader&) = delete;

        // 毎フレーム呼ぶ。ファイルが変わっていれば読み直す。list を入れ替えたら true。
        // 変更が無いフレームでは、ヒープを確保しない。
        bool Update(Asset::BuildSceneList& list);

      private:
        BuildSceneListReloader() = default;

        std::unique_ptr<SettingsFileWatcher> watcher;
        std::filesystem::path project_directory;
        std::string last_error;
    };
}
