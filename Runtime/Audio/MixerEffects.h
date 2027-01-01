#pragma once

#include <memory>
#include <span>

#include "Audio/AudioVoice.h"

namespace SDEngine::Audio
{
    // グループの音を加工するもの 1 つ。確保するのは、作るときだけ。
    // Process、IsSilent、Reset は、音のスレッドが呼ぶ。確保、ログ、待ちをしない。
    class IMixerEffect
    {
      public:
        virtual ~IMixerEffect() = default;
        // interleaved（左右を交互）を書き換える。長さは MIX_SEGMENT_FRAMES × 2 以下。
        // parameters は、種類ごとの添字（FilterParameter、EchoParameter）で並べた値。範囲の外の値は、ここで収める。
        // 作ったあとと Reset のあとの初めの呼び出しでは、すぐに parameters の値にする。
        // ほかの呼び出しでは、GAIN_RAMP_FRAMES で滑らかに変える。
        virtual void Process(std::span<float> interleaved, std::span<const float> parameters) noexcept = 0;
        // 中に残った音が、聞こえない大きさ（SILENCE_LEVEL）より小さいか。
        [[nodiscard]] virtual bool IsSilent() const noexcept = 0;
        // 中に残った音を捨てる。
        virtual void Reset() noexcept = 0;
    };

    // -140 dB。
    inline constexpr float SILENCE_LEVEL = 1.0e-7f;

    // Echo は、作るときに 5 秒分（約 2 MB）の入れ物を確保する。
    [[nodiscard]] std::unique_ptr<IMixerEffect> CreateMixerEffect(MixerEffectType type);
}
