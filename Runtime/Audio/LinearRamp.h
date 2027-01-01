#pragma once

#include <cstdint>

namespace SDEngine::Audio
{
    // 大きさを変える長さ（5 ms）。短いと音が割れ、長いと打つ音の出だしが鈍る。
    inline constexpr uint32_t GAIN_RAMP_FRAMES = 240;

    // GAIN_RAMP_FRAMES で直線に変わる値。音のスレッドが使う。
    struct LinearRamp
    {
        float value = 0.0f;
        float target = 0.0f;
        float step = 0.0f;
        uint32_t frames_left = 0;

        void SetTarget(float new_target) noexcept
        {
            if (new_target == this->target)
            {
                return;
            }
            this->target = new_target;
            this->step = (new_target - this->value) / static_cast<float>(GAIN_RAMP_FRAMES);
            this->frames_left = GAIN_RAMP_FRAMES;
        }

        void Snap(float new_target) noexcept
        {
            this->value = new_target;
            this->target = new_target;
            this->frames_left = 0;
        }

        // 今の値を返して、1 フレーム進める。
        [[nodiscard]] float Next() noexcept
        {
            const float current = this->value;
            if (this->frames_left != 0)
            {
                --this->frames_left;
                // 足し算の誤差を残さないよう、最後は目標の値そのものにする。
                this->value = this->frames_left == 0 ? this->target : this->value + this->step;
            }
            return current;
        }
    };
}
