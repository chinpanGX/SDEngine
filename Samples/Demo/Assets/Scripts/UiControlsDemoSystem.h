#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "Core/Guid.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    // UI Controls Demo の再生中の状態（ランタイム専用。保存しない、エディタに送らない）。
    // UiControlsDemoSystem が付ける。
    struct UiControlsDemoState
    {
        static constexpr bool DIGEST_UNTRACKED = true;

        int32_t click_count = 0;
        // 前に Text へ書いた値。空なら、まだ書いていない。
        std::optional<int32_t> shown_click_count;
        std::optional<bool> shown_is_on;
        std::optional<float> shown_value;
    };

    // 再生中に、UiControlsDemo の指す部品の値を、対応する Text に書く。値が前に書いたものと同じフレームは、
    // Text を書かない。部品か Text の参照が無効な行は飛ばし、ほかの行は動く。
    // UI の操作のシステムは Initialization で先に動くので、同じフレームの操作を読める。
    class UiControlsDemoSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;

      private:
        // 毎フレーム使い回す（定常状態で確保しない）。
        std::vector<Guid> missing;
    };
}
