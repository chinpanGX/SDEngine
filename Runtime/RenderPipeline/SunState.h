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
        [[nodiscard]] bool Update(const Float3& to_light, const Float3& radiance, bool uniform,
                                  bool has_sun = true) noexcept;

        // 最後の Update が、続いた動きではない切り替わりだったか（最初の呼び出し、太陽の有無か
        // 一様な環境の有無の変化）。切り替わりは、止まっていなくても環境キューブの全面を
        // 1 フレームで作る。エディタにつないだランタイムは、空のワールドを描いた次のフレームに
        // シーンの太陽が入り、面を分けると古い環境光が 6 フレーム残るため。
        [[nodiscard]] bool IsJump() const noexcept
        {
            return this->jump;
        }

      private:
        bool reference_has_sun = true;
        bool jump = false;
        Float3 reference_direction = {0, 1, 0};
        Float3 reference_radiance = {0, 0, 0};
        bool reference_uniform = false;
        bool has_reference = false;
    };
}
