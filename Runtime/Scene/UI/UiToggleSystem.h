#pragma once

#include <vector>

#include "Core/Guid.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    // 押された Toggle の is_on を反対にして、同じグループのほかをオフにする。Toggle に ToggleState を付けて、消す。
    // UiSelectableSystem のあと、スクリプトのシステムの前に動く。スクリプトは、同じフレームに変わった値を読める。
    class UiToggleSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;

      private:
        // 毎フレーム確保しないように、使い回す。
        std::vector<Guid> removed;
    };
}
