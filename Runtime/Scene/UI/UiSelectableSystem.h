#pragma once

#include <vector>

#include "Core/Guid.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    // 部品（Button など）の押す判定をして、SelectableState に書く。部品に SelectableState を付けて、消す。
    // UiPointerSystem のあと、スクリプトのシステムの前に動く。スクリプトは、同じフレームに WasClicked を読める。
    // 左ボタンだけが部品を動かす。中で押して中で離したフレームだけ、押されたことにする。
    class UiSelectableSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;

      private:
        // 毎フレーム確保しないように、使い回す。
        std::vector<Guid> removed;
    };
}
