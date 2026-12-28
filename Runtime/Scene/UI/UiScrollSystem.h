#pragma once

#include <vector>

#include "Core/Guid.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    // Scroll Rect の中身を、マウスのドラッグとホイールで動かす。ScrollRect に ScrollRectState を付けて、消す。
    // UiSelectableSystem の前に動く。ドラッグを始めたフレームに、押している部品を離すため。
    class UiScrollSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;

      private:
        // 毎フレーム確保しないように、使い回す。
        std::vector<Guid> changed;
    };
}
