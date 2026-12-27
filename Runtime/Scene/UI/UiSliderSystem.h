#pragma once

#include <vector>

#include "Core/Guid.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    // 押している Slider の value を、マウスの位置から決める。Slider に SliderState を付けて、消す。
    // UiSelectableSystem のあと、スクリプトのシステムの前に動く。スクリプトは、同じフレームに変わった値を読める。
    class UiSliderSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;

      private:
        // 毎フレーム確保しないように、使い回す。
        std::vector<Guid> changed;
    };
}
