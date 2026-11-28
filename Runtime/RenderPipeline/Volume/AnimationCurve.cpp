#include "pch.h"

#include "RenderPipeline/Volume/AnimationCurve.h"

#include <algorithm>
#include <cmath>

namespace SDEngine::RenderPipeline
{
    namespace
    {
        constexpr int32_t INFINITY_LOOP = 4;
        constexpr int32_t INFINITY_PING_PONG = 8;
        constexpr int32_t INFINITY_CLAMP = 2;

        // 時間を [first, last] の中へ折り返す。Clamp は呼ばない。
        float Wrap(float time, float first, float last, CurveWrapMode mode)
        {
            const float length = last - first;
            if (length <= 0.0f)
            {
                return first;
            }
            const float u = time - first;
            if (mode == CurveWrapMode::Loop)
            {
                return first + (u - std::floor(u / length) * length);
            }
            const float period = length * 2.0f;
            const float m = u - std::floor(u / period) * period;
            return first + (m <= length ? m : period - m);
        }

        // キー 2 つの間のエルミート補間。傾きが無限大なら、右のキーまで左の値を保つ（Unity の階段）。
        float Hermite(const CurveKey& a, const CurveKey& b, float time)
        {
            const float dt = b.time - a.time;
            if (dt <= 0.0f)
            {
                return b.value;
            }
            if (std::isinf(a.out_slope) || std::isinf(b.in_slope))
            {
                return time >= b.time ? b.value : a.value;
            }
            const float s = (time - a.time) / dt;
            const float s2 = s * s;
            const float s3 = s2 * s;
            return (2 * s3 - 3 * s2 + 1) * a.value + (s3 - 2 * s2 + s) * a.out_slope * dt +
                   (-2 * s3 + 3 * s2) * b.value + (s3 - s2) * b.in_slope * dt;
        }
    }

    CurveWrapMode WrapModeFromInfinity(int32_t infinity)
    {
        if (infinity == INFINITY_LOOP)
        {
            return CurveWrapMode::Loop;
        }
        if (infinity == INFINITY_PING_PONG)
        {
            return CurveWrapMode::PingPong;
        }
        return CurveWrapMode::Clamp;
    }

    int32_t InfinityFromWrapMode(CurveWrapMode mode)
    {
        switch (mode)
        {
        case CurveWrapMode::Loop:
            return INFINITY_LOOP;
        case CurveWrapMode::PingPong:
            return INFINITY_PING_PONG;
        default:
            return INFINITY_CLAMP;
        }
    }

    AnimationCurve::AnimationCurve(std::initializer_list<Keyframe> keys, CurveWrapMode pre_wrap_mode,
                                   CurveWrapMode post_wrap_mode)
    {
        curve_.keys.assign(keys.begin(), keys.end());
        curve_.pre_infinity = InfinityFromWrapMode(pre_wrap_mode);
        curve_.post_infinity = InfinityFromWrapMode(post_wrap_mode);
    }

    float AnimationCurve::Evaluate(float time) const
    {
        return Evaluate(curve_, time);
    }

    float AnimationCurve::Evaluate(const Curve& curve, float time)
    {
        const auto& keys = curve.keys;
        if (keys.empty())
        {
            return 0.0f;
        }
        if (keys.size() == 1)
        {
            return keys[0].value;
        }
        const float first = keys.front().time;
        const float last = keys.back().time;
        if (time < first)
        {
            const CurveWrapMode mode = WrapModeFromInfinity(curve.pre_infinity);
            if (mode == CurveWrapMode::Clamp)
            {
                return keys.front().value;
            }
            time = Wrap(time, first, last, mode);
        }
        else if (time > last)
        {
            const CurveWrapMode mode = WrapModeFromInfinity(curve.post_infinity);
            if (mode == CurveWrapMode::Clamp)
            {
                return keys.back().value;
            }
            time = Wrap(time, first, last, mode);
        }
        // time が属する区間を探す（キーは時間順）。
        size_t right = 1;
        while (right + 1 < keys.size() && keys[right].time < time)
        {
            ++right;
        }
        return Hermite(keys[right - 1], keys[right], time);
    }
}
