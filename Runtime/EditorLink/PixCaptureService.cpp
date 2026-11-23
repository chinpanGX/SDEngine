#include "pch.h"
#include "EditorLink/PixCaptureService.h"

#include "Core/Log.h"
#include "RenderHardwareInterface/PixCapture.h"

namespace SDEngine::EditorLink
{
    PixCaptureService::PixCaptureService(RenderHardwareInterface::PixCapture& capture_target,
                                         std::filesystem::path directory, SendFunction send_function)
        : capture(capture_target), captures_directory(std::move(directory)), send(std::move(send_function))
    {
    }

    bool PixCaptureService::HandleMessage(const Envelope& envelope)
    {
        if (envelope.kind != MessageKind::Command || envelope.type != CapturePix::TYPE_NAME)
        {
            return false;
        }
        if (!this->capture.IsAvailable())
        {
            LogWarning("[EditorLink] CapturePix を断った: PIX のキャプチャは使えない（--pix で起動していない）");
            this->send(MakeEnvelope(PixCaptured{.ok = false, .path = {}, .error = "PIX のキャプチャは使えない"}));
            return true;
        }
        const std::filesystem::path path =
            RenderHardwareInterface::PixCapture::MakeCaptureFileName(this->captures_directory);
        if (!this->capture.RequestCapture(path))
        {
            LogWarning("[EditorLink] CapturePix を断った: 前のキャプチャがまだ終わっていない");
            this->send(
                MakeEnvelope(PixCaptured{.ok = false, .path = {}, .error = "前のキャプチャがまだ終わっていない"}));
        }
        return true;
    }

    void PixCaptureService::SendStatus()
    {
        this->send(MakeEnvelope(PixStatus{.available = this->capture.IsAvailable()}));
    }

    void PixCaptureService::Update()
    {
        const auto result = this->capture.TakeResult();
        if (!result)
        {
            return;
        }
        if (result->ok)
        {
            LogInfo(std::format("PIX のキャプチャを書いた: {}", result->path.string()));
        }
        else
        {
            LogWarning(std::format("PIX のキャプチャに失敗した: {}", result->error));
        }
        this->send(MakeEnvelope(PixCaptured{.ok = result->ok,
                                            .path = result->ok ? result->path.generic_string() : std::string(),
                                            .error = result->error}));
    }
}
