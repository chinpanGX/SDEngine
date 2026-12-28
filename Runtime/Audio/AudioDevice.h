#pragma once

#include <functional>
#include <memory>
#include <span>
#include <string>

#include "Core/Result.h"

namespace SDEngine::Audio
{
    // 音の出力の装置の入口。テストは、偽物に差し替える。
    class IAudioDevice
    {
      public:
        // 装置が、音のスレッドから呼ぶ。interleaved は、左右を交互に並べた 48000 Hz の出力。
        using RenderCallback = std::function<void(std::span<float> interleaved)>;

        virtual ~IAudioDevice() = default;

        // 既定の出力を、48000 Hz のステレオで開いて始める。失敗したら、理由を返す。
        // 失敗のあとと Close のあとに、もう一度呼べる。
        [[nodiscard]] virtual Result<void, std::string> Open(RenderCallback callback) = 0;

        // callback が終わるまで待つ。戻ったあとは、callback を呼ばない。開いていなければ何もしない。
        virtual void Close() noexcept = 0;
    };

    // OS の既定の出力の装置。
    [[nodiscard]] std::unique_ptr<IAudioDevice> CreateDefaultAudioDevice();
}
