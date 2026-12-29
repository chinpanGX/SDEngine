#pragma once

#include "Scene/System.h"

namespace SDEngine::Scene
{
    // 再生中に、UiInputDemo の指す Input Field が確定したフレームだけ、あいさつの文を Text に書く。
    // UI の操作のシステムは Initialization で先に動くので、同じフレームの確定を読める。
    class UiInputDemoSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;
    };
}
