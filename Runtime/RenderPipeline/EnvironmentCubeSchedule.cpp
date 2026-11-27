#include "pch.h"
#include "RenderPipeline/EnvironmentCubeSchedule.h"

#include <algorithm>

namespace SDEngine::RenderPipeline
{
    EnvironmentCubeSchedule::EnvironmentCubeSchedule(EnvironmentCubeSettings settings) noexcept
        : faces_per_frame(std::clamp(settings.faces_per_frame, 1u, 6u))
    {
    }

    EnvironmentCubeSchedule::Step EnvironmentCubeSchedule::Advance(bool sun_moved, bool force_full) noexcept
    {
        if (force_full || (sun_moved && this->idle))
        {
            this->next = 0;
            this->idle = false;
            return {.faces = std::span<const uint32_t>(this->faces), .swap = true};
        }
        if (!sun_moved && this->next == 0)
        {
            this->idle = true;
            return {};
        }
        // 動いている間は、途中の周期を終わらせる（太陽が止まっても最後の面まで作る）。
        const uint32_t count = std::min(this->faces_per_frame, 6u - this->next);
        const Step step{.faces = std::span<const uint32_t>(this->faces).subspan(this->next, count),
                        .swap = this->next + count == 6};
        this->next = step.swap ? 0 : this->next + count;
        this->idle = false;
        return step;
    }
}
