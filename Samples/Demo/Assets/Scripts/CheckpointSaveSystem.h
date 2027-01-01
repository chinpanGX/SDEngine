#pragma once

#include "Scene/System.h"

namespace SDEngine::Scene
{
    // CheckpointSaver を持つエンティティの近くの Collectible を集めて消し、集めるたびに進み具合を保存する。
    class CheckpointSaveSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;
    };
}
