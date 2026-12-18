#pragma once

#include <cstdint>
#include <vector>

#include "Core/Guid.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    // 再生中に、有効な VirtualCamera のうち priority の最も高いもの（同じなら、あとで有効になったもの）を選び、
    // CameraBrain と Camera と Transform を持つエンティティの Transform に、その位置と向きを書く。
    // 選ぶものが替わったら、Brain の Default Blend で補間する。Brain が複数あれば、どれも同じ仮想カメラを使う。
    // 仮想カメラの動きのコンポーネントが Transform を書いたあと、TransformSystem の前に動く。
    class CameraBrainSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;

      private:
        // 毎フレーム使い回す（定常状態で確保しない）。
        std::vector<Guid> missing_virtual_cameras;
        std::vector<Guid> missing_brains;
        uint64_t activation_counter = 0;
    };
}
