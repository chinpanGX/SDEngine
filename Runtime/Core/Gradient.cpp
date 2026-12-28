#include "pch.h"

#include "Core/Gradient.h"

#include <algorithm>
#include <cmath>

#include "Core/Reflection/FieldJson.h"
#include "Core/Reflection/Reflect.h"
#include "Core/SrgbConversion.h"

namespace SDEngine
{
    SDENGINE_SHARED_ENUM(GradientMode, Blend, Fixed)

    namespace
    {
        constexpr double TICKS_MAX = 65535.0;

        float MixInSrgb(float from, float to, float ratio) noexcept
        {
            const float a = LinearToSrgb(from);
            const float b = LinearToSrgb(to);
            return SrgbToLinear(a + (b - a) * ratio);
        }

        // 時間が time 以上の最初の点と、混ぜる割合。割合が 1 のときは、その点の値だけを使う。
        // keys は空でないこと。
        template <typename Key> struct Segment
        {
            const Key* key;
            const Key* previous;
            float ratio;
        };

        template <typename Key> Segment<Key> FindSegment(const std::vector<Key>& keys, GradientMode mode, float time)
        {
            const float clamped = std::clamp(time, keys.front().time, keys.back().time);
            const auto found = std::ranges::find_if(keys, [clamped](const Key& key) { return key.time >= clamped; });
            const Key& key = *found;
            if (key.time == clamped || mode == GradientMode::Fixed)
            {
                return {&key, &key, 1.0f};
            }
            // ここでは、前の点の時間 < clamped < key.time。最初の点は、収めた時間以上なので、前の点が必ずある。
            const Key& previous = *(found - 1);
            return {&key, &previous, (clamped - previous.time) / (key.time - previous.time)};
        }
    }

    uint32_t GradientTimeToTicks(float time) noexcept
    {
        const double clamped = std::clamp(static_cast<double>(time), 0.0, 1.0);
        return static_cast<uint32_t>(std::lround(clamped * TICKS_MAX));
    }

    float GradientTimeFromTicks(uint32_t ticks) noexcept
    {
        return static_cast<float>(static_cast<double>(ticks) / TICKS_MAX);
    }

    Color MixColorInSrgb(const Color& from, const Color& to, float ratio) noexcept
    {
        return Color{MixInSrgb(from.r, to.r, ratio), MixInSrgb(from.g, to.g, ratio), MixInSrgb(from.b, to.b, ratio),
                     from.a + (to.a - from.a) * ratio};
    }

    Color EvaluateGradient(const Gradient& gradient, float time)
    {
        Color result{1.0f, 1.0f, 1.0f, 1.0f};
        if (!gradient.color_keys.empty())
        {
            const auto segment = FindSegment(gradient.color_keys, gradient.mode, time);
            // 混ぜないときは、点の色を変換に通さない。往復の誤差を入れないため。
            const Color& to = segment.key->color;
            const Color mixed = segment.ratio == 1.0f ? to : MixColorInSrgb(segment.previous->color, to, segment.ratio);
            result.r = mixed.r;
            result.g = mixed.g;
            result.b = mixed.b;
        }
        if (!gradient.alpha_keys.empty())
        {
            const auto segment = FindSegment(gradient.alpha_keys, gradient.mode, time);
            result.a = segment.previous->alpha + (segment.key->alpha - segment.previous->alpha) * segment.ratio;
        }
        return result;
    }
}
