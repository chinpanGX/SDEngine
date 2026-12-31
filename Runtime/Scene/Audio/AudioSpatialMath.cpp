#include "pch.h"
#include "Scene/Audio/AudioSpatialMath.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

#include "Core/AnimationCurve.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr float DEFAULT_MIN_DISTANCE = 1.0f;
        constexpr float DEFAULT_MAX_DISTANCE = 500.0f;

        // 0 以上の有限の値にする。無限大のままだと、Linear の式が 無限大 − 無限大 になる。
        [[nodiscard]] float ToDistance(float value, float default_value)
        {
            return std::isnan(value) ? default_value : std::clamp(value, 0.0f, FLT_MAX);
        }

        // std::clamp は、数でない値をそのまま返す。先に調べる。
        [[nodiscard]] float ToUnit(float value, float default_value)
        {
            return std::isnan(value) ? default_value : std::clamp(value, 0.0f, 1.0f);
        }
    }

    float ComputeRolloff(const AudioSource& source, float distance)
    {
        if (!std::isfinite(distance))
        {
            return 0.0f;
        }
        const float clamped_distance = std::max(distance, 0.0f);
        const float min_distance = ToDistance(source.min_distance, DEFAULT_MIN_DISTANCE);
        const float max_distance = ToDistance(source.max_distance, DEFAULT_MAX_DISTANCE);
        switch (source.volume_rolloff)
        {
        case AudioRolloffMode::Linear:
            if (clamped_distance <= min_distance)
            {
                return 1.0f;
            }
            // ここで止めるので、下の割り算の分母は 0 より大きい。
            if (clamped_distance >= max_distance)
            {
                return 0.0f;
            }
            return (max_distance - clamped_distance) / (max_distance - min_distance);
        case AudioRolloffMode::Custom: {
            const float time = max_distance > 0.0f ? std::min(1.0f, clamped_distance / max_distance) : 0.0f;
            return ToUnit(AnimationCurve::Evaluate(source.volume_rolloff_curve, time), 0.0f);
        }
        case AudioRolloffMode::Logarithmic:
        default:
            return clamped_distance <= min_distance ? 1.0f : min_distance / clamped_distance;
        }
    }

    PanGains ComputeStereoGains(const Vector3& offset)
    {
        double side = 0.0;
        if (std::isfinite(offset.x) && std::isfinite(offset.y) && std::isfinite(offset.z))
        {
            // float の 2 乗は、大きな座標で無限大になる。
            const double length =
                std::hypot(static_cast<double>(offset.x), static_cast<double>(offset.y), static_cast<double>(offset.z));
            if (length > 0.0)
            {
                side = std::clamp(static_cast<double>(offset.x) / length, -1.0, 1.0);
            }
        }
        // 上下と前後は、右の成分を通してだけ効く。真後ろは、正面と同じ。
        const double root = std::sqrt(2.0 - side * side);
        return PanGains{.left = static_cast<float>((root - side) / 2.0),
                        .right = static_cast<float>((root + side) / 2.0)};
    }

    AudioVoiceGains ComputeVoiceGains(const AudioSource& source, uint32_t channel_count,
                                      const AudioSpatialState& spatial)
    {
        const PanGains pan = ComputePanGains(source.stereo_pan, static_cast<int32_t>(channel_count));
        const float blend = ToUnit(source.spatial_blend, 0.0f);
        // 位置を見ない音は、式を通さない。位置を足す前と、1 ビットも変えないため。
        if (blend == 0.0f)
        {
            return AudioVoiceGains{.left = pan.left, .right = pan.right};
        }
        const float flat = 1.0f - blend;
        // 減衰と左右は、別々に混ぜてから掛ける。
        const float level = flat + blend * spatial.rolloff;
        AudioVoiceGains gains;
        gains.left = level * (flat * pan.left + blend * spatial.gains.left);
        gains.right = level * (flat * pan.right + blend * spatial.gains.right);
        if (channel_count > 1)
        {
            gains.left_to_right = level * blend * spatial.gains.right;
            gains.right_to_left = level * blend * spatial.gains.left;
        }
        return gains;
    }
}
