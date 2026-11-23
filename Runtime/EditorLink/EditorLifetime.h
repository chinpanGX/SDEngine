#pragma once

#include <cstdint>
#include <optional>

#include "EditorLink/EditorSession.h"
#include "EditorLink/Protocol/Envelope.h"

namespace SDEngine::EditorLink
{
    // --editor-pid のプロセスが終わったかを見る（孤児の対策。21_通信と同期 3.4 節）。
    // 開けなかった（すでに無い）ときは、終わったものとして扱う。権限が無くて開けないときは、見張らない。
    // pid が無いときは、終わらない。
    class EditorProcessWatcher
    {
      public:
        explicit EditorProcessWatcher(std::optional<uint32_t> pid);
        ~EditorProcessWatcher();

        EditorProcessWatcher(const EditorProcessWatcher&) = delete;
        EditorProcessWatcher& operator=(const EditorProcessWatcher&) = delete;

        [[nodiscard]] bool HasExited() const;

      private:
        void* handle = nullptr;
        bool gone = false;
    };

    // ランタイムが終わる理由（エディタ側の都合）。
    enum class EditorExitReason : uint8_t
    {
        // エディタから Shutdown を受けた。
        SHUTDOWN,
        // --editor-pid のエディタのプロセスが終わった。
        EDITOR_PROCESS_EXITED,
        // エディタとの接続が閉じた（--no-exit-on-disconnect が無いとき）。
        DISCONNECTED,
    };

    // エディタ側の都合でランタイムが終わるかを決める（Shutdown、エディタのプロセスの終了、切断）。
    // フレームの先頭で、受信メッセージごとに NoteMessage を、そのあとに CheckExit を呼ぶ。
    // HelloReject の終了コードは、EditorSession::GetExitRequest が持つ（別の経路）。
    class EditorLifetime
    {
      public:
        // exit_on_disconnect が false のとき、切断では終わらない（--no-exit-on-disconnect）。
        EditorLifetime(std::optional<uint32_t> editor_pid, bool exit_on_disconnect);

        // 受けたメッセージを見る。Shutdown なら、終了を求められたと覚える。
        void NoteMessage(const Envelope& envelope);

        // 終わる理由があれば返す。Shutdown、エディタのプロセスの終了、切断の順に見る。
        [[nodiscard]] std::optional<EditorExitReason> CheckExit(const EditorSession& session) const;

        [[nodiscard]] bool IsShutdownRequested() const;

      private:
        EditorProcessWatcher watcher;
        bool exit_on_disconnect;
        bool shutdown_requested = false;
    };

    // 終わる理由のログ用の文。
    [[nodiscard]] const char* DescribeExitReason(EditorExitReason reason);
}
