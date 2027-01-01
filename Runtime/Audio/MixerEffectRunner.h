#pragma once

#include <memory>
#include <span>

#include "Audio/AudioVoice.h"
#include "Audio/LinearRamp.h"
#include "Audio/MixerEffects.h"

namespace SDEngine::Audio
{
    // 加工 1 つを動かす。Bypass の切り替えを滑らかにし、無音のあいだは計算を飛ばす。
    // 確保するのは、作るときだけ。Process と Reset は、音のスレッドが呼ぶ。確保、ログ、待ちをしない。
    class MixerEffectRunner
    {
      public:
        explicit MixerEffectRunner(MixerEffectType type);

        // interleaved（左右を交互）を書き換える。長さは MIX_SEGMENT_FRAMES × 2 以下。
        // Bypass が落ち着いているあいだは、波形に触らない。
        // 作ったあとの初めの呼び出しで is_new_group が偽なら、掛けない波形から混ぜ替える。
        // 鳴っているグループに足した加工が、急に効かないようにするため。
        void Process(std::span<float> interleaved, const MixerEffectDesc& desc, bool is_new_group) noexcept;

        // 残りを捨てる。次の Process は、混ぜ替えずに、すぐに is_bypassed の状態から始める。
        void Reset() noexcept;

      private:
        std::unique_ptr<IMixerEffect> effect;
        // 1 が加工、0 が元の波形。
        LinearRamp mix;
        bool has_processed = false;
        bool starts_at_target = false;
    };
}
