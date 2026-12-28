#pragma once

#include "Scene/System.h"

namespace SDEngine::Scene
{
    // WalkInput と Animator を両方持つエンティティの Animator Controller に、W キーを押しているかを書く。
    // 書いたフレームに遷移が始まるように、AnimatorSystem の前に動く。play_input が無ければ何もしない。
    class WalkInputSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;
    };
}
