#pragma once

#include <filesystem>
#include <functional>

#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/Protocol/Messages.h"

namespace SDEngine::RenderHardwareInterface
{
    class PixCapture;
}

namespace SDEngine::EditorLink
{
    // PIX のキャプチャ（FR-DBG-08）のエディタとのやり取り。CapturePix を受けて PixCapture に依頼し、PixStatus と
    // PixCaptured を返す。フレームの前後でキャプチャを始めて終えるのは、メインループの PixCapture::OnFrameBegin /
    // OnFrameEnd。 メインスレッドだけで使う。
    class PixCaptureService
    {
      public:
        using SendFunction = std::function<void(const Envelope&)>;

        // captures_directory は .wpix を書くフォルダ（Build/Captures/。D-ENG-52）。capture は、この寿命より長く生きる。
        PixCaptureService(RenderHardwareInterface::PixCapture& capture, std::filesystem::path captures_directory,
                          SendFunction send);

        // CapturePix なら処理して true。ほかのメッセージは何もせず false。
        // PIX が使えないとき、前のキャプチャが終わっていないときは、すぐ PixCaptured（ok = false）で答える。
        bool HandleMessage(const Envelope& envelope);

        // PixStatus を送る。エディタとつないで、RuntimeReady を送ったあとに 1 回呼ぶ。
        void SendStatus();

        // 終わったキャプチャがあれば PixCaptured で知らせる。フレームの終わりに毎回呼ぶ。
        void Update();

      private:
        RenderHardwareInterface::PixCapture& capture;
        std::filesystem::path captures_directory;
        SendFunction send;
    };
}
