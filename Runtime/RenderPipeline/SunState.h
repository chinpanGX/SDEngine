#pragma once

#include "Core/Math.h"

namespace SDEngine::RenderPipeline
{
    // 太陽が動いたかの判定（FR-TOD-03）。向きが MOVED_ANGLE_DEG 度以上変わったか、放射輝度（色 × 強さ）が相対
    // MOVED_RELATIVE_INTENSITY
    // 以上変わったか、一様な環境の有無が変わったとき。最後に「動いた」と答えた太陽と比べるので、ゆっくりの動きも積もって検出される。
    class SunState
    {
      public:
        static constexpr float MOVED_ANGLE_DEG = 0.01f;
        static constexpr float MOVED_RELATIVE_INTENSITY = 1e-4f;

        // radiance は色 × 強さ（一様な環境のときは、その放射輝度）。最初の呼び出しは true。
        [[nodiscard]] bool Update(const Float3& to_light, const Float3& radiance, bool uniform) noexcept;

      private:
        Float3 reference_direction = {0, 1, 0};
        Float3 reference_radiance = {0, 0, 0};
        bool reference_uniform = false;
        bool has_reference = false;
    };
}
