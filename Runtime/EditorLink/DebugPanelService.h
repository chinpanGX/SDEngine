#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Core/DebugPanel.h"
#include "EditorLink/Protocol/Envelope.h"

namespace SDEngine::EditorLink
{
    // エディタとつなぐ、Rendering Debugger のランタイム側の受け口（FR-DBG-01。29_RenderingDebugger 3.5 節）。
    // DebugGetPanels に定義と revision を返し、定義が変わったら DebugPanelsChanged を送り、DebugSubscribe
    // されたパネルの 値だけを DebugValues で送る。DebugSetWidget と DebugInvoke の revision が違えば StaleRevision
    // を返す。 メインスレッドだけで使う。送る先は関数で受け取るので、接続が無くてもテストできる。
    class DebugPanelService
    {
      public:
        using Clock = std::chrono::steady_clock;
        // エンベロープを送る先（EditorSession::Send など）。
        using SendFunction = std::function<void(const Envelope&)>;

        // 既定は 5 Hz。10 Hz まで（Stats と同じ上限）。
        static constexpr std::chrono::milliseconds DEFAULT_INTERVAL{200};
        static constexpr std::chrono::milliseconds MIN_INTERVAL{100};

        // panels は呼ぶ側が持ち続ける。
        DebugPanelService(DebugPanels& panels, SendFunction send);

        // Rendering Debugger のメッセージなら処理して true。ほかのメッセージは何もせず false。
        // 壊れた本文は、ログを書いて捨てる（処理した扱いで true）。
        bool HandleMessage(const Envelope& envelope);

        // メインループから毎フレーム呼ぶ。定義が変わっていれば DebugPanelsChanged を 1 回送り、購読があって間隔が
        // たっていれば DebugValues を送る。
        void Update(Clock::time_point now);

        // 購読中のパネルの名前（HandleMessage の DebugSubscribe が決める。テストで見る）。
        [[nodiscard]] const std::vector<std::string>& GetSubscribedPanels() const;

        [[nodiscard]] std::chrono::milliseconds GetInterval() const;

      private:
        void HandleGetPanels(const Envelope& envelope);
        void HandleSubscribe(const Envelope& envelope);
        void HandleSetWidget(const Envelope& envelope);
        void HandleInvoke(const Envelope& envelope);
        void SendStale();

        DebugPanels& panels;
        SendFunction send;
        std::vector<std::string> subscribed;
        std::chrono::milliseconds interval = DEFAULT_INTERVAL;
        std::optional<Clock::time_point> last_sent;
        int32_t notified_revision;
    };
}
