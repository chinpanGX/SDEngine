#include "pch.h"

#include "RenderPipeline/Exposure.h"

#include <algorithm>
#include <cmath>

namespace SDEngine::RenderPipeline
{
    float ComputeEv100(float aperture, float shutter_speed, float iso) noexcept
    {
        // 演算の順は Exposure.hlsli と同じにする（相対誤差 1e-5 の比較のため）。
        return std::log2(aperture * aperture / shutter_speed * 100.0f / iso);
    }

    float ComputeExposureFromEv100(float ev100) noexcept
    {
        return 1.0f / (1.2f * std::exp2(ev100));
    }

    float ComputeEvFromLuminance(float luminance) noexcept
    {
        // L * 100 / 12.5 = L * 8。
        return std::log2(luminance * 8.0f);
    }

    uint32_t ComputeHistogramBin(float luminance, float ev_min, float ev_max) noexcept
    {
        if (!(luminance > 0.0f))
        {
            return 0;
        }
        const float ev = ComputeEvFromLuminance(luminance);
        const float t = std::clamp((ev - ev_min) / (ev_max - ev_min), 0.0f, 1.0f);
        return std::min(EXPOSURE_HISTOGRAM_BIN_COUNT - 1,
                        static_cast<uint32_t>(t * static_cast<float>(EXPOSURE_HISTOGRAM_BIN_COUNT)));
    }

    uint32_t ComputeMeteringWeight(int32_t mode, float u, float v) noexcept
    {
        const float dx = u - 0.5f;
        const float dy = v - 0.5f;
        const float distance_squared = dx * dx + dy * dy;
        if (mode == 1)
        {
            return distance_squared <= 0.05f * 0.05f ? 1u : 0u;
        }
        if (mode == 2)
        {
            return distance_squared <= 0.25f * 0.25f ? 4u : 1u;
        }
        return 1u;
    }

    float ComputeTargetEv(std::span<const uint32_t> bins, float ev_min, float ev_max, float low_percent,
                          float high_percent, float limit_min, float limit_max, float compensation,
                          float fallback_ev) noexcept
    {
        float total = 0.0f;
        for (const uint32_t count : bins)
        {
            total += static_cast<float>(count);
        }
        if (total <= 0.0f)
        {
            return fallback_ev;
        }
        const float low = total * low_percent * 0.01f;
        const float high = total * high_percent * 0.01f;
        const float bin_width = (ev_max - ev_min) / static_cast<float>(EXPOSURE_HISTOGRAM_BIN_COUNT);
        float cumulative = 0.0f;
        float weighted_ev = 0.0f;
        float weight = 0.0f;
        for (size_t i = 0; i < bins.size(); ++i)
        {
            const float count = static_cast<float>(bins[i]);
            const float overlap = std::max(0.0f, std::min(cumulative + count, high) - std::max(cumulative, low));
            weighted_ev += overlap * (ev_min + (static_cast<float>(i) + 0.5f) * bin_width);
            weight += overlap;
            cumulative += count;
        }
        const float ev = weight > 0.0f ? weighted_ev / weight : fallback_ev;
        return std::clamp(ev, limit_min, limit_max) - compensation;
    }

    float AdaptEv(float current, float target, float delta_seconds, float speed_dark_to_light,
                  float speed_light_to_dark) noexcept
    {
        const float speed = target > current ? speed_dark_to_light : speed_light_to_dark;
        return current + (target - current) * (1.0f - std::exp(-delta_seconds * speed));
    }
}
