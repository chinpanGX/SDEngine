#pragma once

#include "Scene/System.h"

namespace SDEngine::Scene
{
    // Placeholder の UiGraphicTint に、見せるか隠すかを書く。停止中も動く。
    class UiInputFieldVisualSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;
    };
}
