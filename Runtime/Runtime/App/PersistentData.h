#pragma once

#include <filesystem>
#include <memory>
#include <optional>

#include "Asset/ProjectSettingsFile.h"
#include "Runtime/CommandLine.h"
#include "Scene/ProjectSettings.h"

namespace SDEngine::App
{
    // main が 1 つだけ作り、起動の処理を囲む。
    class PersistentDataScope
    {
      public:
        // --persistent-data-dir があれば、そのフォルダを SetPersistentDataPath に渡す。無ければ何もしない。
        explicit PersistentDataScope(const CommandLineOptions& options);
        // 裏のセーブを書き終えてから、PlayerPrefs を保存し、RemoveTemporaryDataPath を呼ぶ。
        // 消せなくても、終了コードは変えない。
        ~PersistentDataScope();
        PersistentDataScope(const PersistentDataScope&) = delete;
        PersistentDataScope& operator=(const PersistentDataScope&) = delete;
    };

    // 利用者の LocalLow。得られなければ、エラーをログに出し、空を返す。フォルダは作らない。
    [[nodiscard]] std::optional<std::filesystem::path> FindPersistentDataRoot();

    // 会社名と製品名から、保存のフォルダを決める。次のときは何もしない:
    // ShouldUsePersistentData が偽、--persistent-data-dir がある、root が空。
    void ApplyPersistentDataPath(const CommandLineOptions& options, const Asset::ProjectSettings& settings,
                                 const std::optional<std::filesystem::path>& root);

    // エディタで会社名か製品名が変わったら、保存のフォルダを決め直す。メインスレッドだけで使う。
    struct PersistentDataReloader
    {
        std::unique_ptr<Scene::ProjectSettingsReloader> settings;
        std::filesystem::path root;

        // 毎フレーム呼ぶ。変更が無いフレームでは、ヒープを確保しない。
        void Update();
    };

    // ApplyPersistentDataPath が何もしない場合は、空を返す。
    // 監視を始められないときは、警告をログに出し、空を返す。
    [[nodiscard]] std::optional<PersistentDataReloader> CreatePersistentDataReloader(
        const CommandLineOptions& options, const std::filesystem::path& project_directory,
        const std::optional<std::filesystem::path>& root);
}
