#pragma once

#include <cstdint>

namespace SDEngine::Scene
{
    // 経過時間をため、一定の時間刻みで何回刻むかを決める。毎フレーム呼ぶので、確保しない。
    class FixedStepClock
    {
      public:
        static constexpr float DEFAULT_STEP_SECONDS = 0.02f;
        // 1 フレームにためる時間の上限。重いフレームのあとに刻みが増え続けるのを止める。
        static constexpr float MAX_FRAME_SECONDS = 0.3333333f;

        // Time Scale を掛けたあとの経過時間をため、このフレームで刻む回数を返す。
        // 0 以下と NaN は、ためない（ためると、そのあとずっと刻まなくなるため）。
        // 上限は渡された時間にだけ掛け、前のフレームの残りには掛けない。
        [[nodiscard]] uint32_t Advance(float delta_seconds) noexcept;

        // ためた時間を 0 にする。刻みの時間は変えない。
        void Reset() noexcept;

        // 0 以下と、有限でない値はバグ。ためた時間は変えないので、短くした直後は、残りが 1 刻み以上になることがある。
        // その分は、次に正の時間を渡した Advance が刻む。
        void SetStepSeconds(float seconds);
        [[nodiscard]] float GetStepSeconds() const noexcept;

        // 最後の刻みのあとにたまっている時間。
        [[nodiscard]] float GetAccumulatedSeconds() const noexcept;

        // たまっている時間の、1 刻みに対する割合。0〜1。
        // 1 で止める（超えると、補間が前の 2 刻みの姿勢の間から出るため）。
        [[nodiscard]] float GetAlpha() const noexcept;

      private:
        float step_seconds = DEFAULT_STEP_SECONDS;
        // float でためると、足し算の丸めで刻みが 1 回少なくなることがある。
        double accumulated_seconds = 0.0;
    };
}
