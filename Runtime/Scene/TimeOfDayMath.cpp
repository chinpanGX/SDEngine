#include "pch.h"
#include "Scene/TimeOfDayMath.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "Scene/TimeOfDay.h"

namespace SDEngine::Scene
{
    Float3 ComputeSunDirection(float time, float orbit_tilt_degrees) noexcept
    {
        const float phi = 2.0f * std::numbers::pi_v<float> * (time - 0.25f);
        const float tau = orbit_tilt_degrees * std::numbers::pi_v<float> / 180.0f;
        const float sin_phi = std::sin(phi);
        return {std::cos(phi), sin_phi * std::cos(tau), -sin_phi * std::sin(tau)};
    }

    float AdvanceTimeOfDay(float time, float delta_seconds, float day_length) noexcept
    {
        const float length = std::max(day_length, TimeOfDay::MIN_DAY_LENGTH);
        const float advanced = time + delta_seconds / length;
        const float wrapped = advanced - std::floor(advanced);
        // float の丸めで 1.0 になることがあるので、0.0 に戻す。
        return wrapped >= 1.0f ? 0.0f : wrapped;
    }

    Quaternion ComputeSunLightRotation(const Float3& sun_direction) noexcept
    {
        const Float4 q = MakeSunLightRotation(sun_direction);
        return {q.x, q.y, q.z, q.w};
    }
}
