#pragma once

#include "Scene/System.h"

namespace SDEngine::Scene
{
    // 再生中に押した 1、2 キー（テンキーも）で、ClipKeyInput と Animator を両方持つエンティティの
    // Animator::current_clip を書く（FR-PLAY-02）。Simulation の段階で AnimatorSystem の前に動く。
    // 書くのは番号だけで、切り替えそのもの（先頭から再生、範囲の外の扱い）は AnimatorSystem が行う。
    // play_input が無ければ何もしない。
    class ClipKeyInputSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;
    };
}
