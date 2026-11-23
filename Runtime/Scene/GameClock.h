#pragma once

#include <cstdint>

#include "Scene/FrameTime.h"

namespace SDEngine::Scene
{
    // 渡された経過時間に Time Scale を掛けて、システムに渡す FrameTime を作る（FR-TIME-03）。
    // 経過時間は外から渡すので、テストは固定の値で回せる。毎フレーム呼ぶので、確保しない（D-ENG-37）。
    class GameClock
    {
      public:
        // raw_delta_seconds に Time Scale を掛けた FrameTime を返し、frame_index を 1 つ進める。
        // 範囲の丸めはエディタが行い、ここでは受け取った値をそのまま使う。
        [[nodiscard]] FrameTime Advance(float raw_delta_seconds);

        void SetTimeScale(float new_time_scale);
        [[nodiscard]] float GetTimeScale() const;

      private:
        float time_scale = 1.0f;
        uint64_t frame_index = 0;
    };
}
