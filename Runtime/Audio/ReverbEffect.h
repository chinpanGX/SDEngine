#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

#include "Audio/DelayLine.h"
#include "Audio/LinearRamp.h"
#include "Audio/MixerEffects.h"

namespace SDEngine::Audio
{
    // 全部の周波数を同じ大きさで通し、時刻だけを散らす遅れ 1 段。確保するのは、作るときだけ。
    class AllpassDelay
    {
      public:
        explicit AllpassDelay(uint32_t length) : line(length + 1, 1), length(length)
        {
        }

        void Reset() noexcept
        {
            this->line.Reset();
        }

        // peak は、入れ物に書いた値の絶対値で大きくする。中に音が残っているかを、呼ぶ側が調べるため。
        [[nodiscard]] float Tick(float input, float gain, float& peak) noexcept
        {
            const float delayed = this->line.Read(this->length);
            const float written = input + gain * delayed;
            this->line.Write(written);
            peak = std::max(peak, std::abs(written));
            return delayed - gain * written;
        }

      private:
        DelayLine line;
        uint32_t length;
    };

    // ある周波数から上か下だけの大きさを変える 1 次のフィルタ。
    class ShelfFilter
    {
      public:
        // gain は倍率。0 より大きい値。frequency（Hz）で、変える量が半分（dB）になる。
        void SetHighShelf(double gain, double frequency) noexcept;
        void SetLowShelf(double gain, double frequency) noexcept;

        void Reset() noexcept
        {
            this->previous_input = 0.0;
            this->previous_output = 0.0;
        }

        [[nodiscard]] double Tick(double input) noexcept
        {
            const double output = this->b0 * input + this->b1 * this->previous_input - this->a1 * this->previous_output;
            this->previous_input = input;
            this->previous_output = output;
            return output;
        }

      private:
        double b0 = 1.0;
        double b1 = 0.0;
        double a1 = 0.0;
        // 状態を入力と出力そのもので持つ。係数が変わっても、状態の意味が変わらない。
        double previous_input = 0.0;
        double previous_output = 0.0;
    };

    // 部屋の響きを足す加工。左右の和から、初期の反射と後の響きを作る。
    // 作るときに、約 0.3 MB の入れ物を確保する。ほかの関数は確保しない。
    // parameters の添字は ReverbParameter。
    class ReverbEffect final : public IMixerEffect
    {
      public:
        ReverbEffect();
        void Process(std::span<float> interleaved, std::span<const float> parameters) noexcept override;
        [[nodiscard]] bool IsSilent() const noexcept override;
        void Reset() noexcept override;

      private:
        static constexpr uint32_t LINE_COUNT = 8;
        static constexpr uint32_t EARLY_STAGE_COUNT = 3;
        static constexpr uint32_t DIFFUSER_COUNT = 4;
        static constexpr uint32_t SLOW_VALUE_COUNT = 8;

        // 係数の元になる値。係数を計算し直すたびに 1 歩進み、GAIN_RAMP_FRAMES で目標に着く。
        struct SteppedRamp
        {
            double value = 0.0;
            double target = 0.0;
            double step = 0.0;
            uint32_t steps_left = 0;
        };

        void UpdateCoefficients() noexcept;
        void ClearState() noexcept;

        LinearRamp dry;
        LinearRamp room;
        LinearRamp reflections;
        LinearRamp reverb;
        std::array<SteppedRamp, SLOW_VALUE_COUNT> slow_values{};
        ShelfFilter high_shelf;
        ShelfFilter low_shelf;
        // 初期の反射と後の響きが始まるまでの遅れを作る入れ物。
        DelayLine predelay;
        SmoothDelay early_tap;
        SmoothDelay late_tap;
        std::array<AllpassDelay, EARLY_STAGE_COUNT> early_left;
        std::array<AllpassDelay, EARLY_STAGE_COUNT> early_right;
        std::array<AllpassDelay, DIFFUSER_COUNT> diffusers;
        std::array<DelayLine, LINE_COUNT> lines;
        std::array<SmoothDelay, LINE_COUNT> line_taps{};
        // 線を 1 周するたびに掛ける倍率。
        std::array<double, LINE_COUNT> line_gains{};
        // 線ごとの、高い音を減らす 1 極のフィルタの係数と状態。
        std::array<double, LINE_COUNT> damping{};
        std::array<double, LINE_COUNT> line_states{};
        double input_gain = 0.0;
        float diffusion_gain = 0.0f;
        // 次に係数を計算し直すまでのフレーム数。
        uint32_t coefficient_countdown = 0;
        bool is_slow_moving = false;
        // 聞こえない値だけを、続けて入れ物に書いたフレームの数。
        uint32_t quiet_frames = UINT32_MAX;
        // 入れ物とフィルタに、何も残っていない。
        bool is_cleared = true;
        // 次の Process で、すぐに渡された値にする。
        bool is_fresh = true;
    };
}
