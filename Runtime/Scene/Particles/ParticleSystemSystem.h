#pragma once

#include <vector>

#include "Scene/Entity.h"
#include "Scene/Particles/ParticleSystem.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    // 再生中に、Particle System の粒を進める。Transform を変えるシステムのあとに動く。
    class ParticleSystemSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;

      private:
        struct StopAction
        {
            Entity entity;
            ParticleStopAction action;
        };
        // 容量を残して使い回す。
        std::vector<StopAction> stop_actions;
    };
}
