#include "pch.h"
#include "Scene/UI/ScrollMath.h"

#include <algorithm>
#include <cmath>

namespace SDEngine::Scene
{
    namespace
    {
        // 丸めの差で動き続けないように、これ以下のずれは合っているとみなす。
        constexpr float OVERFLOW_EPSILON = 0.001f;
        constexpr float MIN_SMOOTH_TIME = 0.0001f;
    }

    float CalculateScrollOverflow(float content_min, float content_size, float view_min, float view_size,
                                  int32_t axis) noexcept
    {
        const float to_min = view_min - content_min;
        const float to_max = (view_min + view_size) - (content_min + content_size);
        const bool is_inside_min = to_min < -OVERFLOW_EPSILON;
        const bool is_inside_max = to_max > OVERFLOW_EPSILON;
        // 両方の端が内側にあるときは、X は左、Y は上に合わせる。
        if (axis == 0)
        {
            return is_inside_min ? to_min : is_inside_max ? to_max : 0.0f;
        }
        return is_inside_max ? to_max : is_inside_min ? to_min : 0.0f;
    }

    float RubberDelta(float overflow, float view_size) noexcept
    {
        if (!(view_size > 0.0f))
        {
            return 0.0f;
        }
        return std::copysign((1.0f - 1.0f / (std::abs(overflow) * 0.55f / view_size + 1.0f)) * view_size, overflow);
    }

    float SmoothDamp(float current, float target, float& velocity, float smooth_time, float delta) noexcept
    {
        const float omega = 2.0f / std::max(MIN_SMOOTH_TIME, smooth_time);
        const float x = omega * delta;
        // exp(-x) の近似。
        const float decay = 1.0f / (1.0f + x + 0.48f * x * x + 0.235f * x * x * x);
        const float change = current - target;
        const float step = (velocity + omega * change) * delta;
        velocity = (velocity - omega * step) * decay;
        const float result = target + (change + step) * decay;
        if ((target > current) == (result > target))
        {
            velocity = 0.0f;
            return target;
        }
        return result;
    }
}
