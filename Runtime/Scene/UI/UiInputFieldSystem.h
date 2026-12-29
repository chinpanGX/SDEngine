#pragma once

#include <vector>

#include "Core/Guid.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    // Input Field を押すと入力を始め、文字とキーを文字列に写す。Input Field に InputFieldState を付けて、消す。
    // 入力中は、キーボードをスクリプトから隠す。
    // UiSelectableSystem のあと、スクリプトのシステムの前に動く。スクリプトは、同じフレームに変わった文字を読める。
    class UiInputFieldSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;

      private:
        // スクリプトが文字を書き換えて、変換中の文字を捨てたら真。
        bool SyncStates(Scene& scene, float unscaled_delta_seconds, bool is_playing);

        // 毎フレーム確保しないように、使い回す。
        std::vector<Guid> changed;
    };
}
