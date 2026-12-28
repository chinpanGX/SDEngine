#pragma once

#include "Scene/System.h"

namespace SDEngine::Scene
{
    // マウスの位置にある UI を探し、UI が使ったマウスのボタンとホイールを PlayInput から消す。
    // PlayInputSystem のあと、スクリプトのシステムの前に動く。UI の上で押し始めたボタンは、離すまで隠す。
    // マウスの位置と移動量、キーボード、ゲームパッドは変えない。play_input が無ければ何もしない。
    class UiPointerSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;
    };
}
