#pragma once

#include <vector>

#include "Core/Guid.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    // 押している Scrollbar の value を、マウスの位置から決める。Scrollbar に ScrollbarState を付けて、消す。
    // UiSelectableSystem のあと、スクリプトのシステムの前に動く。中身は、同じフレームの UiLayoutSystem が動かす。
    class UiScrollbarSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;

      private:
        // 毎フレーム確保しないように、使い回す。
        std::vector<Guid> changed;
    };
}
