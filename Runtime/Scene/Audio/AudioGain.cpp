#include "pch.h"
#include "Scene/Audio/AudioGain.h"

#include <algorithm>
#include <cmath>

namespace SDEngine::Scene
{
    PanGains ComputePanGains(float stereo_pan, int32_t channel_count)
    {
        // std::clamp は NaN をそのまま返すので、先に替える。
        const float pan = std::isnan(stereo_pan) ? 0.0f : std::clamp(stereo_pan, -1.0f, 1.0f);
        if (channel_count == 1)
        {
            return PanGains{std::sqrt((1.0f - pan) * 0.5f), std::sqrt((1.0f + pan) * 0.5f)};
        }
        return PanGains{std::min(1.0f, 1.0f - pan), std::min(1.0f, 1.0f + pan)};
    }
}
