#include "pch.h"
#include "Scene/Audio/AudioSpatialMath.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <numbers>

#include "Core/AnimationCurve.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr float DEFAULT_MIN_DISTANCE = 1.0f;
        constexpr float DEFAULT_MAX_DISTANCE = 500.0f;
        constexpr float DEFAULT_DOPPLER_LEVEL = 1.0f;
        constexpr float MAX_DOPPLER_LEVEL = 5.0f;
        constexpr float MAX_SPREAD = 360.0f;
        constexpr double SOUND_SPEED = 343.0;
        // 音速の手前で倍率が無限大になるのを防ぐためだけの上限。聞こえる上限は、声の値を作る側が決める。
        constexpr double MAX_DOPPLER_RATIO = 1'000'000.0;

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

        [[nodiscard]] float ToSpread(float value)
        {
            return std::isnan(value) ? 0.0f : std::clamp(value, 0.0f, MAX_SPREAD);
        }

        // 長さ 1 の向きの、右と前の成分。向きが決まらなければ、どちらも 0。
        struct Direction
        {
            double side = 0.0;
            double front = 0.0;
        };

        [[nodiscard]] Direction ToDirection(const Vector3& offset)
        {
            if (!std::isfinite(offset.x) || !std::isfinite(offset.y) || !std::isfinite(offset.z))
            {
                return Direction{};
            }
            // float の 2 乗は、大きな座標で無限大になる。
            const double length =
                std::hypot(static_cast<double>(offset.x), static_cast<double>(offset.y), static_cast<double>(offset.z));
            if (length <= 0.0)
            {
                return Direction{};
            }
            return Direction{.side = static_cast<double>(offset.x) / length,
                             .front = static_cast<double>(offset.z) / length};
        }

        // 上下と前後は、右の成分を通してだけ効く。真後ろは、正面と同じ。
        [[nodiscard]] PanGains ToSideGains(double side)
        {
            const double clamped_side = std::clamp(side, -1.0, 1.0);
            const double root = std::sqrt(2.0 - clamped_side * clamped_side);
            return PanGains{.left = static_cast<float>((root - clamped_side) / 2.0),
                            .right = static_cast<float>((root + clamped_side) / 2.0)};
        }
    }

    AudioSpatialSettings GetAudioSpatialSettings(const AudioSource& source)
    {
        return {.spatial_blend = ToUnit(source.spatial_blend, 0.0f),
                .min_distance = ToDistance(source.min_distance, DEFAULT_MIN_DISTANCE),
                .max_distance = ToDistance(source.max_distance, DEFAULT_MAX_DISTANCE)};
    }

    float ComputeRolloff(const AudioSource& source, float distance)
    {
        if (!std::isfinite(distance))
        {
            return 0.0f;
        }
        const float clamped_distance = std::max(distance, 0.0f);
        const AudioSpatialSettings settings = GetAudioSpatialSettings(source);
        const float min_distance = settings.min_distance;
        const float max_distance = settings.max_distance;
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
        return ToSideGains(ToDirection(offset).side);
    }

    SpreadGains ComputeSpreadGains(const Vector3& offset, float spread)
    {
        const float clamped_spread = ToSpread(spread);
        if (clamped_spread == 0.0f)
        {
            const PanGains gains = ComputeStereoGains(offset);
            return SpreadGains{.left_channel = gains, .right_channel = gains};
        }
        const Direction direction = ToDirection(offset);
        const double half_angle = static_cast<double>(clamped_spread) * std::numbers::pi / 360.0;
        const double side = direction.side * std::cos(half_angle);
        const double turn = direction.front * std::sin(half_angle);
        return SpreadGains{.left_channel = ToSideGains(side - turn), .right_channel = ToSideGains(side + turn)};
    }

    float ComputeDopplerPitch(float strength, float listener_speed, float source_speed)
    {
        const double closing = SOUND_SPEED - static_cast<double>(source_speed);
        const double ratio =
            closing > 0.0 ? std::min(MAX_DOPPLER_RATIO, (SOUND_SPEED + static_cast<double>(listener_speed)) / closing)
                          : MAX_DOPPLER_RATIO;
        return static_cast<float>(std::max(0.0, 1.0 + static_cast<double>(strength) * (ratio - 1.0)));
    }

    float GetDopplerStrength(const AudioSource& source)
    {
        const float level = std::isnan(source.doppler_level)
                                ? DEFAULT_DOPPLER_LEVEL
                                : std::clamp(source.doppler_level, 0.0f, MAX_DOPPLER_LEVEL);
        return GetAudioSpatialSettings(source).spatial_blend * level;
    }

    AudioVoiceGains ComputeVoiceGains(const AudioSource& source, uint32_t channel_count,
                                      const AudioSpatialState& spatial)
    {
        // 広げたモノラルの音は、左右が同じステレオの音として計算し、最後に 1 つにまとめる。
        const bool is_widened = channel_count == 1 && ToSpread(source.spread) > 0.0f;
        const bool is_stereo = channel_count > 1 || is_widened;
        const PanGains pan = ComputePanGains(source.stereo_pan, is_stereo ? 2 : 1);
        const float blend = GetAudioSpatialSettings(source).spatial_blend;
        AudioVoiceGains gains{.left = pan.left, .right = pan.right};
        // 位置を見ない音は、式を通さない。位置を足す前と、1 ビットも変えないため。
        if (blend != 0.0f)
        {
            const float flat = 1.0f - blend;
            // 減衰と左右は、別々に混ぜてから掛ける。
            const float level = flat + blend * spatial.rolloff;
            const PanGains& left_channel = spatial.gains.left_channel;
            const PanGains& right_channel = spatial.gains.right_channel;
            gains.left = level * (flat * pan.left + blend * left_channel.left);
            gains.right = level * (flat * pan.right + blend * right_channel.right);
            if (is_stereo)
            {
                gains.left_to_right = level * blend * left_channel.right;
                gains.right_to_left = level * blend * right_channel.left;
            }
        }
        if (is_widened)
        {
            return AudioVoiceGains{.left = (gains.left + gains.right_to_left) / 2.0f,
                                   .right = (gains.right + gains.left_to_right) / 2.0f};
        }
        return gains;
    }
}
