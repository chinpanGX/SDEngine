#include "pch.h"
#include "EditorLink/DebugPanelService.h"

#include <algorithm>

#include "Core/Log.h"
#include "EditorLink/Protocol/Messages.h"

namespace SDEngine::EditorLink
{
    DebugPanelService::DebugPanelService(DebugPanels& target, SendFunction send_function)
        : panels(target), send(std::move(send_function)), notified_revision(target.GetRevision())
    {
    }

    bool DebugPanelService::HandleMessage(const Envelope& envelope)
    {
        if (envelope.kind == MessageKind::Query && envelope.type == DebugGetPanels::TYPE_NAME)
        {
            this->HandleGetPanels(envelope);
            return true;
        }
        if (envelope.kind != MessageKind::Command)
        {
            return false;
        }
        if (envelope.type == DebugSubscribe::TYPE_NAME)
        {
            this->HandleSubscribe(envelope);
            return true;
        }
        if (envelope.type == DebugSetWidget::TYPE_NAME)
        {
            this->HandleSetWidget(envelope);
            return true;
        }
        if (envelope.type == DebugInvoke::TYPE_NAME)
        {
            this->HandleInvoke(envelope);
            return true;
        }
        return false;
    }

    void DebugPanelService::HandleGetPanels(const Envelope& envelope)
    {
        DebugGetPanelsResult result;
        result.revision = this->panels.GetRevision();
        result.definitions = WriteDebugPanelDefinitions(this->panels);
        Envelope response = MakeEnvelope(result);
        response.corr = envelope.corr;
        response.ok = true;
        // この版を送ったので、DebugPanelsChanged は、これより新しい版のときだけ送る。
        this->notified_revision = result.revision;
        this->send(response);
    }

    void DebugPanelService::HandleSubscribe(const Envelope& envelope)
    {
        const auto message = ReadMessage<DebugSubscribe>(envelope);
        if (!message)
        {
            LogWarning("[EditorLink] DebugSubscribe の本文を読めない");
            return;
        }
        this->subscribed.clear();
        for (const std::string& name : message->panels)
        {
            if (this->panels.Find(name) != nullptr &&
                std::ranges::find(this->subscribed, name) == this->subscribed.end())
            {
                this->subscribed.push_back(name);
            }
        }
        this->interval =
            message->hz > 0 ? std::max(MIN_INTERVAL, std::chrono::milliseconds(1000 / message->hz)) : DEFAULT_INTERVAL;
        // 購読を変えたら、次の Update ですぐ値を送る。
        this->last_sent.reset();
    }

    void DebugPanelService::SendStale()
    {
        StaleRevision stale;
        stale.revision = this->panels.GetRevision();
        this->send(MakeEnvelope(stale));
    }

    void DebugPanelService::HandleSetWidget(const Envelope& envelope)
    {
        const auto message = ReadMessage<DebugSetWidget>(envelope);
        if (!message)
        {
            LogWarning("[EditorLink] DebugSetWidget の本文を読めない");
            return;
        }
        if (message->revision != this->panels.GetRevision())
        {
            this->SendStale();
            return;
        }
        IDebugPanel* panel = this->panels.Find(message->panel);
        if (panel == nullptr || !panel->SetWidget(message->widget, message->value))
        {
            LogWarning(
                std::format("[EditorLink] DebugSetWidget を受け取れない: {}/{}", message->panel, message->widget));
        }
    }

    void DebugPanelService::HandleInvoke(const Envelope& envelope)
    {
        const auto message = ReadMessage<DebugInvoke>(envelope);
        if (!message)
        {
            LogWarning("[EditorLink] DebugInvoke の本文を読めない");
            return;
        }
        if (message->revision != this->panels.GetRevision())
        {
            this->SendStale();
            return;
        }
        IDebugPanel* panel = this->panels.Find(message->panel);
        if (panel == nullptr || !panel->Invoke(message->widget))
        {
            LogWarning(std::format("[EditorLink] DebugInvoke を受け取れない: {}/{}", message->panel, message->widget));
        }
    }

    void DebugPanelService::Update(Clock::time_point now)
    {
        if (const int32_t revision = this->panels.GetRevision(); revision != this->notified_revision)
        {
            this->notified_revision = revision;
            DebugPanelsChanged changed;
            changed.revision = revision;
            this->send(MakeEnvelope(changed));
        }
        if (this->subscribed.empty() || (this->last_sent && now - *this->last_sent < this->interval))
        {
            return;
        }
        this->last_sent = now;
        DebugValues values;
        values.revision = this->panels.GetRevision();
        for (const std::string& name : this->subscribed)
        {
            if (IDebugPanel* panel = this->panels.Find(name))
            {
                DebugValueWriter writer;
                panel->WriteValues(writer);
                values.values[name] = writer.GetValues();
            }
        }
        this->send(MakeEnvelope(values));
    }

    const std::vector<std::string>& DebugPanelService::GetSubscribedPanels() const
    {
        return this->subscribed;
    }

    std::chrono::milliseconds DebugPanelService::GetInterval() const
    {
        return this->interval;
    }
}
