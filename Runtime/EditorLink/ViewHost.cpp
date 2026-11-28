#include "pch.h"

#include "EditorLink/ViewHost.h"

#include "Core/Log.h"

namespace SDEngine::EditorLink
{
    ViewHost::ViewHost(IViewSurface& surface, SendFunction send, int32_t view_id)
        : surface(surface), send(std::move(send)), view_id(view_id)
    {
        this->surface.SetEvents({.on_focus = [this](bool focused) { this->NotifyFocus(focused); },
                                 .on_drop = [this](std::string_view guid, int32_t x,
                                                   int32_t y) { this->NotifyDrop(std::string(guid), x, y); },
                                 .on_input = [this](const InputEvent& event) { this->NotifyInput(event); }});
    }

    ViewHost::~ViewHost()
    {
        this->surface.Detach();
    }

    bool ViewHost::HandleMessage(const Envelope& envelope)
    {
        // 自分のビューのメッセージだけ処理する（Scene と Game の 2 つのホストが同じメッセージを受ける）。
        const auto owns = [this, &envelope]<typename T>() {
            const auto message = ReadMessage<T>(envelope);
            return message && message->view_id == this->view_id;
        };
        if (envelope.type == ViewAttach::TYPE_NAME)
        {
            if (owns.template operator()<ViewAttach>())
            {
                this->HandleAttach(envelope);
            }
            return true;
        }
        if (envelope.type == ViewDetach::TYPE_NAME)
        {
            if (owns.template operator()<ViewDetach>())
            {
                this->surface.Detach();
            }
            return true;
        }
        if (envelope.type == ViewResize::TYPE_NAME)
        {
            this->HandleResize(envelope);
            return true;
        }
        if (envelope.type == QueryView::TYPE_NAME)
        {
            if (owns.template operator()<QueryView>())
            {
                this->HandleQuery(envelope);
            }
            return true;
        }
        return false;
    }

    void ViewHost::HandleAttach(const Envelope& envelope)
    {
        const auto message = ReadMessage<ViewAttach>(envelope);
        if (!message || message->view_id != this->view_id || message->parent_hwnd == 0 || message->width <= 0 ||
            message->height <= 0)
        {
            LogWarning("[EditorLink] ViewAttach の本文が正しくない");
            return;
        }
        // 入れ物を作り直したエディタは、Detach を送らずに、新しい親で Attach を送り直す（FR-SV-01 の 3.4 節の (1)）。
        this->surface.Detach();
        this->pending_resize.reset();
        {
            const std::lock_guard lock(this->events_mutex);
            this->pending_events.clear();
        }
        const auto attached =
            this->surface.Attach(static_cast<uint64_t>(message->parent_hwnd), static_cast<uint32_t>(message->width),
                                 static_cast<uint32_t>(message->height));
        if (!attached)
        {
            LogError(std::format("[EditorLink] ViewAttach で描画先を作れない: 0x{:08X}",
                                 static_cast<uint32_t>(attached.error())));
            this->Emit(MakeEnvelope(ViewLost{.view_id = this->view_id, .reason = "AttachFailed"}));
            return;
        }
        this->Emit(MakeEnvelope(ViewReady{.view_id = this->view_id,
                                          .width = static_cast<int32_t>(this->surface.GetWidth()),
                                          .height = static_cast<int32_t>(this->surface.GetHeight())}));
    }

    void ViewHost::HandleResize(const Envelope& envelope)
    {
        const auto message = ReadMessage<ViewResize>(envelope);
        if (!message)
        {
            LogWarning("[EditorLink] ViewResize の本文を読めない");
            return;
        }
        this->Enqueue(*message);
    }

    void ViewHost::HandleQuery(const Envelope& envelope)
    {
        // 同じフレームで先に届いた ViewResize を反映してから答える。エディタが、送った大きさをすぐ確かめられるように。
        this->ApplyPendingResize();
        Envelope response = MakeEnvelope(this->AnswerQueryView());
        response.corr = envelope.corr;
        response.ok = true;
        this->Emit(response);
    }

    void ViewHost::Enqueue(const ViewResize& resize)
    {
        if (resize.view_id == this->view_id)
        {
            this->pending_resize = resize;
        }
    }

    void ViewHost::BeginFrame()
    {
        if (this->surface.IsAttached() && !this->surface.IsParentAlive())
        {
            this->ReportLost("ParentLost");
        }
        this->ApplyPendingResize();
        this->FlushEvents();
    }

    void ViewHost::ApplyPendingResize()
    {
        const std::optional<ViewResize> resize = std::exchange(this->pending_resize, std::nullopt);
        // 0 は、パネルが畳まれたときなど。スワップチェーンは 0 にできないので、前の大きさのまま待つ。
        if (!resize || !this->surface.IsAttached() || resize->width <= 0 || resize->height <= 0 ||
            (static_cast<uint32_t>(resize->width) == this->surface.GetWidth() &&
             static_cast<uint32_t>(resize->height) == this->surface.GetHeight()))
        {
            return;
        }
        const auto resized =
            this->surface.Resize(static_cast<uint32_t>(resize->width), static_cast<uint32_t>(resize->height));
        if (!resized)
        {
            LogError(std::format("[EditorLink] スワップチェーンの大きさを変えられない: 0x{:08X}",
                                 static_cast<uint32_t>(resized.error())));
            this->ReportLost("ResizeFailed");
        }
    }

    void ViewHost::ReportLost(std::string_view reason)
    {
        this->surface.Detach();
        this->Emit(MakeEnvelope(ViewLost{.view_id = this->view_id, .reason = std::string(reason)}));
    }

    QueryViewResult ViewHost::AnswerQueryView() const
    {
        QueryViewResult result;
        result.view_id = this->view_id;
        result.attached = this->surface.IsAttached();
        if (result.attached)
        {
            result.width = static_cast<int32_t>(this->surface.GetWidth());
            result.height = static_cast<int32_t>(this->surface.GetHeight());
        }
        return result;
    }

    void ViewHost::NotifyFocus(bool focused)
    {
        // 入力のキューにも、キーと同じ順で積む（FR-PLAY-01。再生中の入力が、フォーカスの有無を見る）。
        this->NotifyInput({.type = focused ? InputEventType::FocusGained : InputEventType::FocusLost});
        const std::lock_guard lock(this->events_mutex);
        this->pending_events.push_back({.type = PendingEvent::Type::Focus, .focused = focused});
    }

    void ViewHost::NotifyDrop(std::string guid, int32_t x, int32_t y)
    {
        const std::lock_guard lock(this->events_mutex);
        this->pending_events.push_back({.type = PendingEvent::Type::Drop, .text = std::move(guid), .x = x, .y = y});
    }

    void ViewHost::SetInputQueue(InputQueue* queue) noexcept
    {
        this->input_queue = queue;
    }

    void ViewHost::NotifyInput(const InputEvent& event)
    {
        if (InputQueue* queue = this->input_queue.load())
        {
            queue->Push(event);
        }
    }

    void ViewHost::Emit(const Envelope& envelope) const
    {
        if (this->send)
        {
            this->send(envelope);
        }
    }

    void ViewHost::FlushEvents()
    {
        std::vector<PendingEvent> events;
        {
            const std::lock_guard lock(this->events_mutex);
            events.swap(this->pending_events);
        }
        // 切り離したあとに届いたイベントは、エディタには意味が無いので捨てる。
        if (!this->surface.IsAttached())
        {
            return;
        }
        for (PendingEvent& event : events)
        {
            switch (event.type)
            {
            case PendingEvent::Type::Focus:
                this->Emit(MakeEnvelope(ViewFocus{.view_id = this->view_id, .focused = event.focused}));
                break;
            case PendingEvent::Type::Drop:
                this->Emit(MakeEnvelope(
                    DropOnView{.view_id = this->view_id, .guid = std::move(event.text), .x = event.x, .y = event.y}));
                break;
            }
        }
    }
}
