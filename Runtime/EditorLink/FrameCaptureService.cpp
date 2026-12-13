#include "pch.h"
#include "EditorLink/FrameCaptureService.h"

#include "Core/Assert.h"
#include "Core/Log.h"
#include "EditorLink/Protocol/ProtocolWriter.h"

namespace SDEngine::EditorLink
{
    FrameCaptureService::FrameCaptureService(SendFunction send_function) : send(std::move(send_function))
    {
    }

    bool FrameCaptureService::HandleMessage(const Envelope& envelope)
    {
        if (envelope.kind != MessageKind::Query || envelope.type != CaptureFrame::TYPE_NAME)
        {
            return false;
        }
        const auto message = ReadMessage<CaptureFrame>(envelope);
        CaptureFrameResult failure;
        if (!message)
        {
            failure.error = "CaptureFrame の本文を読めない";
        }
        else if (message->view_id != SCENE_VIEW_ID && message->view_id != GAME_VIEW_ID)
        {
            failure.error = std::format("知らないビュー: {}", message->view_id);
        }
        else if (message->path.empty())
        {
            failure.error = "path が空";
        }
        else if (message->settle_frames < 0)
        {
            failure.error = std::format("settle_frames が負: {}", message->settle_frames);
        }
        else if (this->pending)
        {
            failure.error = "前の CaptureFrame がまだ終わっていない";
        }
        else
        {
            this->pending = *message;
            this->settle_frames_left = message->settle_frames;
            this->pending_corr = envelope.corr;
            return true;
        }
        LogWarning(std::format("[EditorLink] CaptureFrame を断った: {}", failure.error));
        Envelope response = MakeEnvelope(failure);
        response.corr = envelope.corr;
        response.ok = true;
        this->send(response);
        return true;
    }

    bool FrameCaptureService::HasPending() const noexcept
    {
        return this->pending.has_value() && this->settle_frames_left == 0;
    }

    bool FrameCaptureService::HasRequest() const noexcept
    {
        return this->pending.has_value();
    }

    void FrameCaptureService::EndFrame() noexcept
    {
        if (this->pending && this->settle_frames_left > 0)
        {
            --this->settle_frames_left;
        }
    }

    const CaptureFrame& FrameCaptureService::GetPending() const
    {
        Check(this->pending.has_value(), "依頼が無いのに GetPending を呼んだ");
        return *this->pending;
    }

    void FrameCaptureService::Complete(uint32_t width, uint32_t height)
    {
        CaptureFrameResult result;
        result.written = true;
        result.width = static_cast<int32_t>(width);
        result.height = static_cast<int32_t>(height);
        this->Reply(result);
    }

    void FrameCaptureService::Fail(std::string_view error)
    {
        CaptureFrameResult result;
        result.error = std::string(error);
        this->Reply(result);
    }

    void FrameCaptureService::Reply(const CaptureFrameResult& result)
    {
        Envelope response = MakeEnvelope(result);
        response.corr = this->pending_corr;
        response.ok = true;
        this->pending.reset();
        this->pending_corr.reset();
        this->settle_frames_left = 0;
        this->send(response);
    }
}
