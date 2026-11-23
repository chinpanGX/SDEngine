#pragma once

#include <filesystem>
#include <latch>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "Core/Result.h"

namespace SDEngine
{
    // パスを比べるための鍵にする。区切りと大文字小文字をそろえ、絶対パスにする（Windows
    // のパスは大文字小文字を区別しないため）。
    [[nodiscard]] std::string NormalizePathKey(std::string_view path);

    // フォルダ（サブフォルダを含む）の変更を、別のスレッドで受け取る（FR-RHI-05）。
    // 受け取るスレッドは StartThread で作る（D-ENG-38）。メインスレッドは TakeChangedPaths で一覧を受け取る。
    class FileWatcher
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<FileWatcher>> Create(const std::filesystem::path& directory);

        ~FileWatcher();
        FileWatcher(const FileWatcher&) = delete;
        FileWatcher& operator=(const FileWatcher&) = delete;

        // 前に呼んだあとに、追加、書き込み、名前の変更があったファイルの絶対パス（UTF-8）。同じパスは 1 回だけ。
        // 返した span は、次に呼ぶまで有効。メンバの std::vector
        // を入れ替えて使い回し、定常状態で確保しない（D-ENG-37）。
        [[nodiscard]] std::span<const std::string> TakeChangedPaths();

        // 前に呼んだあとに、削除、または名前の変更で無くなったファイルとフォルダの絶対パス（UTF-8）。同じパスは 1
        // 回だけ。 返した span は、次に呼ぶまで有効（FR-PRJ-03。.meta の削除と移動を GUID の表に反映するため）。
        [[nodiscard]] std::span<const std::string> TakeRemovedPaths();

      private:
        FileWatcher() = default;

        void Watch(const std::stop_token& stop_token);

        std::filesystem::path directory;
        // HANDLE。公開ヘッダに windows.h の型を出さないため void* で持つ。
        void* directory_handle = nullptr;
        void* stop_event = nullptr;
        // pending_paths を守る。受け取るスレッドが書き、メインスレッドが入れ替える。
        std::mutex mutex;
        std::vector<std::string> pending_paths;
        std::vector<std::string> taken_paths;
        std::vector<std::string> pending_removed_paths;
        std::vector<std::string> taken_removed_paths;
        // 最初の ReadDirectoryChangesW を出すまでは、変更を取りこぼす。Create はこれが下りるまで待つ。
        std::latch armed{1};
        // 最初の監視を始められたか。armed を下ろす前に受け取るスレッドが書き、Create が armed.wait() のあとに読む。
        HRESULT start_result = S_OK;
        std::jthread thread;
    };
}
