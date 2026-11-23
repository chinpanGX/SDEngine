#include "pch.h"
#include "EditorLink/RenderGraphSnapshotSender.h"

#include "Core/Log.h"
#include "EditorLink/Protocol/Messages.h"
#include "RenderGraph/RenderGraphSnapshotJson.h"

namespace SDEngine::EditorLink
{
    RenderGraphSnapshotSender::RenderGraphSnapshotSender(SendFunction send_function) : send(std::move(send_function))
    {
    }

    bool RenderGraphSnapshotSender::HandleMessage(const Envelope& envelope)
    {
        if (envelope.kind != MessageKind::Command || envelope.type != SetRenderGraphLive::TYPE_NAME)
        {
            return false;
        }
        const auto message = ReadMessage<SetRenderGraphLive>(envelope);
        if (!message)
        {
            LogWarning("[EditorLink] SetRenderGraphLive の本文を読めない");
            return true;
        }
        this->live = message->live;
        // Paused にしたときに取り（Q-DBG-02）、Live に戻したときは止めていた間の変化を追いつかせる。
        this->send_requested = true;
        return true;
    }

    bool RenderGraphSnapshotSender::Update(const RenderGraph::RenderGraph& graph)
    {
        const uint64_t hash = graph.GetStructureHash();
        const bool changed = !this->last_hash || *this->last_hash != hash;
        this->last_hash = hash;
        if (!this->send_requested && !(this->live && changed))
        {
            return false;
        }
        this->send_requested = false;

        const RenderGraph::RenderGraphSnapshot snapshot = graph.CaptureSnapshot();
        const nlohmann::json json = RenderGraph::ToJson(snapshot);
        RenderGraphSnapshot message;
        message.passes = json["passes"];
        message.resources = json["resources"];
        message.accesses = json["accesses"];
        this->send(MakeEnvelope(message));
        LogInfo(FormatLogLine(snapshot));
        return true;
    }

    bool RenderGraphSnapshotSender::IsLive() const noexcept
    {
        return this->live;
    }

    std::string RenderGraphSnapshotSender::FormatLogLine(const RenderGraph::RenderGraphSnapshot& snapshot)
    {
        std::string line = LOG_LINE_PREFIX;
        for (size_t index = 0; index < snapshot.passes.size(); ++index)
        {
            if (index > 0)
            {
                line += ',';
            }
            line += snapshot.passes[index].name;
        }
        return line;
    }
}
