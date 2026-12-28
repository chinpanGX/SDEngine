#include "pch.h"
#include "Scene/UI/ScrollMath.h"

#include <algorithm>
#include <cmath>

namespace SDEngine::Scene
{
    namespace
    {
        // 丸めの差で動き続けないように、これ以下のすき間は合っているとみなす。
        constexpr float GAP_TOLERANCE = 0.001f;
        // 引くほど重くなる度合い。Unity の Scroll Rect（Elastic）で、引いた量と見える量を測り（枠は 100、200、400。
        // 引いた量は枠の 5 倍まで）、RubberDelta の式の係数を逆に求めると、引いた量が 0 でない 120 組の全部で 0.55
        // になった。
        constexpr float RUBBER_STIFFNESS = 0.55f;
        constexpr float MIN_SMOOTH_TIME = 0.0001f;
    }

    float CalculateScrollOverflow(float content_min, float content_size, float view_min, float view_size,
                                  int32_t axis) noexcept
    {
        // 枠の中に見えている、中身の外のすき間。始まりの側と終わりの側。
        const float start_gap = content_min - view_min;
        const float end_gap = (view_min + view_size) - (content_min + content_size);
        const bool has_start_gap = start_gap > GAP_TOLERANCE;
        const bool has_end_gap = end_gap > GAP_TOLERANCE;
        // 中身が枠より小さいと、両方にすき間ができる。寄せる端は、X が左（始まり）、Y が上（終わり）。
        const bool prefers_start = axis == 0;
        if (has_start_gap && (prefers_start || !has_end_gap))
        {
            return -start_gap;
        }
        return has_end_gap ? end_gap : 0.0f;
    }

    float RubberDelta(float overflow, float view_size) noexcept
    {
        if (!(view_size > 0.0f))
        {
            return 0.0f;
        }
        // 引くほど 1 から 0 へ近づく比。見せる量は (1 - 比) x 枠で、枠の大きさには届かない。
        const float pull = std::abs(overflow);
        const float slack = 1.0f / (pull * RUBBER_STIFFNESS / view_size + 1.0f);
        return std::copysign((1.0f - slack) * view_size, overflow);
    }

    // 臨界減衰のばね。Lowe の Critically Damped Ease-In/Ease-Out Smoothing（Game Programming Gems 4 の 1.10）の式で、
    // exp(-x) を有理式で近似する。先を超えたら、先で止める。行き過ぎて揺れるのを防ぐため。
    float SmoothDamp(float current, float target, float& velocity, float smooth_time, float delta) noexcept
    {
        const float frequency = 2.0f / std::max(MIN_SMOOTH_TIME, smooth_time);
        const float x = frequency * delta;
        const float decay = 1.0f / (1.0f + x + 0.48f * x * x + 0.235f * x * x * x);
        const float offset = current - target;
        const float push = (velocity + frequency * offset) * delta;
        velocity = (velocity - frequency * push) * decay;
        const float next = target + (offset + push) * decay;

        const bool is_rising = target > current;
        const bool has_passed = is_rising ? next > target : !(next > target);
        if (has_passed)
        {
            velocity = 0.0f;
            return target;
        }
        return next;
    }

    float ClampScrollRatio(float value, float fallback) noexcept
    {
        return std::isfinite(value) ? std::clamp(value, 0.0f, 1.0f) : fallback;
    }

    HandleAnchors ComputeHandleAnchors(float value, float size, bool is_reversed) noexcept
    {
        // つまみは、棒から自分の長さを引いた残りの上を動く。
        const float length = ClampScrollRatio(size, 1.0f);
        const float travel = 1.0f - length;
        const float begin = ClampScrollRatio(value, 0.0f) * travel;
        if (is_reversed)
        {
            return {.min = 1.0f - begin - length, .max = 1.0f - begin};
        }
        return {.min = begin, .max = begin + length};
    }

    float ComputeScrollbarSize(float content_size, float view_size, float overflow) noexcept
    {
        if (!(content_size > 0.0f))
        {
            return 1.0f;
        }
        const float visible = view_size - std::abs(overflow);
        return ClampScrollRatio(visible / content_size, 1.0f);
    }

    std::optional<float> ComputeScrollbarDragValue(float cursor, float container_min, float container_size,
                                                   float handle_size, float size, bool is_reversed) noexcept
    {
        const float travel = container_size * (1.0f - ClampScrollRatio(size, 1.0f));
        // つまみの中心を cursor に合わせるので、つまみの始まりは長さの半分だけ手前。
        const float handle_begin = cursor - container_min - handle_size * 0.5f;
        const float ratio = handle_begin / travel;
        if (!(travel > 0.0f) || !std::isfinite(ratio))
        {
            return std::nullopt;
        }
        const float value = std::clamp(ratio, 0.0f, 1.0f);
        return is_reversed ? 1.0f - value : value;
    }
}
