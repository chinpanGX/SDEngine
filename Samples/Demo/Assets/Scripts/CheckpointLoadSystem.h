#pragma once

#include "Scene/System.h"

namespace SDEngine::Scene
{
    // 最初のフレームにセーブを読み、CheckpointSaver を持つエンティティを、前に保存した位置に戻す。
    // 前に集めた物は消す。セーブが無いか壊れていれば、シーンのまま初めから始める。
    class CheckpointLoadSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;
    };
}
