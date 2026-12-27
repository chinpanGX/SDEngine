#pragma once

#include "Scene/System.h"

namespace SDEngine::Scene
{
    // 毎フレーム、補間した体の姿勢を Transform に書く。同じフレームのスクリプトとワールド行列が、表示と同じ姿勢を
    // 読むように、Simulation の最初に動く。
    class RigidbodyInterpolationSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;
    };
}
