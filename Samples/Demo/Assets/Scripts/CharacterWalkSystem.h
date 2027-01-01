#pragma once

#include "Scene/System.h"

namespace SDEngine::Scene
{
    // CharacterWalk と Character Controller を両方持つエンティティを、SimpleMove で歩かせる。
    // 重力は SimpleMove が足すので、横の速さだけを渡す。
    class CharacterWalkSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;
    };
}
