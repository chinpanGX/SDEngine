#pragma once

#include "Scene/System.h"

namespace SDEngine::Scene
{
    // 再生中に、SceneSwitcher の条件（スペースキーか時間）を満たしたら、次のシーンへの切り替えを 1 回頼む。
    // 同じフレームに 2 つ以上が条件を満たしても、頼むのは最初の 1 つだけ。
    class SceneSwitcherSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;
    };
}
