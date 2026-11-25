#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Core/Input.h"
#include "Core/Result.h"
#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/Protocol/Messages.h"

namespace SDEngine::EditorLink
{
    // 描画先のウィンドウのスレッドから呼ばれる入力のイベント。
    struct ViewSurfaceEvents
    {
        std::function<void(bool focused)> on_focus;
        // guid は 32 桁の小文字。x と y は、描画先の画素の座標。
        std::function<void(std::string_view guid, int32_t x, int32_t y)> on_drop;
        // マウスとキーの入力（カメラ操作。FR-SV-03）。
        std::function<void(const InputEvent& event)> on_input;
    };

    // エディタの入れ物に埋め込む描画先（子ウィンドウとスワップチェーン）。ViewHost がこの窓口だけを使うので、
    // GPU なしでテストできる。メインスレッドから呼ぶ（SetEvents は Attach より前に 1 回）。
    class IViewSurface
    {
      public:
        virtual ~IViewSurface() = default;

        [[nodiscard]] virtual Result<void> Attach(uint64_t parent_handle, uint32_t width, uint32_t height) = 0;
        // つながっていなければ何もしない。入力のイベントは、戻ったあとは来ない。
        virtual void Detach() = 0;
        [[nodiscard]] virtual Result<void> Resize(uint32_t width, uint32_t height) = 0;
        [[nodiscard]] virtual bool IsAttached() const = 0;
        // 親のウィンドウが消えていないか。
        [[nodiscard]] virtual bool IsParentAlive() const = 0;
        [[nodiscard]] virtual uint32_t GetWidth() const = 0;
        [[nodiscard]] virtual uint32_t GetHeight() const = 0;
        virtual void SetEvents(ViewSurfaceEvents events) = 0;
    };

    // Scene View の埋め込みの受け口（FR-SV-01。21_通信と同期 3.4 節）。ViewAttach、ViewResize、ViewDetach、QueryView
    // を受け、 ViewReady、ViewLost、ViewFocus、Shortcut、DropOnView を送る。メインスレッドで使う。ただし Notify... は、
    // ウィンドウのスレッドからも呼べる（ためておき、フレームの先頭で、起きた順に送る）。
    class ViewHost
    {
      public:
        using SendFunction = std::function<void(const Envelope&)>;

        // surface は呼ぶ側が持ち続け、ViewHost より後に壊す。
        // view_id は、このホストが受け持つビュー（Scene は 0、Game は 1）。ほかの view_id のメッセージは処理しない。
        explicit ViewHost(IViewSurface& surface, SendFunction send = {}, int32_t view_id = SCENE_VIEW_ID);
        // 描画先のスレッドを止めてから壊れる（そのスレッドが、この ViewHost を呼ぶため）。
        ~ViewHost();
        ViewHost(const ViewHost&) = delete;
        ViewHost& operator=(const ViewHost&) = delete;

        // ViewAttach、ViewDetach、ViewResize、QueryView なら処理して true。ほかは何もせず false。
        bool HandleMessage(const Envelope& envelope);

        // 最新の 1 つだけを残す（Q-VP-03）。つながっていないときの BeginFrame は、捨てる。
        void Enqueue(const ViewResize& resize);

        // フレームの先頭で呼ぶ。親が消えていれば ViewLost を送って切り離し、残っている大きさの変更を 1 回だけ使い、
        // ためたイベントを送る。
        void BeginFrame();

        // Present が失敗したなど、描画先を使えなくなったとき。切り離して ViewLost を送る。
        void ReportLost(std::string_view reason);

        [[nodiscard]] QueryViewResult AnswerQueryView() const;

        void NotifyFocus(bool focused);
        void NotifyDrop(std::string guid, int32_t x, int32_t y);

        // 子ウィンドウが受けたマウスとキーの入力を積む先（FR-SV-03）。ウィンドウのスレッドから積むので、キューは
        // ViewHost より長く生きること。 null なら捨てる。
        void SetInputQueue(InputQueue* queue) noexcept;
        void NotifyInput(const InputEvent& event);

      private:
        struct PendingEvent
        {
            enum class Type : uint8_t
            {
                Focus,
                Drop,
            };

            Type type = Type::Focus;
            bool focused = false;
            std::string text;
            int32_t x = 0;
            int32_t y = 0;
        };

        void HandleAttach(const Envelope& envelope);
        void HandleResize(const Envelope& envelope);
        void HandleQuery(const Envelope& envelope);
        void ApplyPendingResize();
        void Emit(const Envelope& envelope) const;
        void FlushEvents();

        IViewSurface& surface;
        SendFunction send;
        int32_t view_id = SCENE_VIEW_ID;
        std::optional<ViewResize> pending_resize;
        std::mutex events_mutex;
        std::vector<PendingEvent> pending_events;
        std::atomic<InputQueue*> input_queue = nullptr;
    };
}
