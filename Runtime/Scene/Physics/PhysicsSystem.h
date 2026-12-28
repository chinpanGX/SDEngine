#pragma once

#include "Asset/PhysicsManagerFile.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    // 1 刻みごとに、物理の世界を進める。スクリプトが Transform に書いた値を同じ刻みで使うので、FixedUpdate
    // の最後に動く。
    // 物理の部品が 1 つも無いシーンでは、世界を作らない。世界は Scene が持つので、停止の全体送りで捨てられる。
    class PhysicsSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;

      private:
        // 設定を渡されなかったときに使う、既定の値。
        Asset::PhysicsManagerSettings default_settings;
    };
}
