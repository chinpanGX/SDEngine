#pragma once

#include <vector>

#include "Core/Guid.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    // 部品の状態の色を Fade Duration の時間で進めて、Target Graphic の UiGraphicTint に書く。
    // 時間は Time Scale を掛ける前の値を使う。一時停止中は進めない。停止中は、補間せずに目標の色にする。
    // このフレームに誰も書かなかった UiGraphicTint は、元に戻して消す。
    class UiSelectableColorSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;

      private:
        // 毎フレーム確保しないように、使い回す。
        std::vector<Guid> removed;
    };
}
