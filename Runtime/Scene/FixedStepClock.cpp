#include "pch.h"
#include "Scene/FixedStepClock.h"

#include <algorithm>
#include <cmath>

#include "Core/Assert.h"

namespace SDEngine::Scene
{
    uint32_t FixedStepClock::Advance(float delta_seconds) noexcept
    {
        // NaN もここで落とすため、否定の形で比べる。
        if (!(delta_seconds > 0.0f))
        {
            return 0;
        }
        this->accumulated_seconds += static_cast<double>(std::min(delta_seconds, MAX_FRAME_SECONDS));
        const double step = static_cast<double>(this->step_seconds);
        uint32_t step_count = 0;
        while (this->accumulated_seconds >= step)
        {
            this->accumulated_seconds -= step;
            ++step_count;
        }
        return step_count;
    }

    void FixedStepClock::Reset() noexcept
    {
        this->accumulated_seconds = 0.0;
    }

    void FixedStepClock::SetStepSeconds(float seconds)
    {
        Check(std::isfinite(seconds) && seconds > 0.0f, "1 刻みの時間は、0 より大きい有限の値にする");
        this->step_seconds = seconds;
    }

    float FixedStepClock::GetStepSeconds() const noexcept
    {
        return this->step_seconds;
    }

    float FixedStepClock::GetAccumulatedSeconds() const noexcept
    {
        return static_cast<float>(this->accumulated_seconds);
    }

    float FixedStepClock::GetAlpha() const noexcept
    {
        return static_cast<float>(std::min(this->accumulated_seconds / static_cast<double>(this->step_seconds), 1.0));
    }
}
