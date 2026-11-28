#include "pch.h"

#include "RenderPipeline/TemporalAA/JitterSequence.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        constexpr uint32_t HALTON_BASE_X = 2;
        constexpr uint32_t HALTON_BASE_Y = 3;
        constexpr double JITTER_CENTER = 0.5;
        // NDC は -1 から 1（幅 2）。画素のずれを NDC のずれにする係数。
        constexpr float NDC_RANGE = 2.0f;

        // Halton 列の index 番目（基数 base）。double で求める（float で求めると基数 3 で 1 ulp ずれうる）。
        double RadicalInverse(uint32_t index, uint32_t base) noexcept
        {
            double result = 0.0;
            double fraction = 1.0 / base;
            for (uint32_t i = index; i > 0; i /= base)
            {
                result += (i % base) * fraction;
                fraction /= base;
            }
            return result;
        }
    }

    Float2 GetHaltonJitter(uint32_t frame_index) noexcept
    {
        const uint32_t index = frame_index % JITTER_SEQUENCE_LENGTH + 1; // 0 番目（0, 0）は使わない
        return {static_cast<float>(RadicalInverse(index, HALTON_BASE_X) - JITTER_CENTER),
                static_cast<float>(RadicalInverse(index, HALTON_BASE_Y) - JITTER_CENTER)};
    }

    Matrix4x4 ApplyJitter(Matrix4x4 projection, Float2 jitter, uint32_t width, uint32_t height) noexcept
    {
        // 画素の y は下向き、NDC の y は上向きなので、y は符号を反す。
        const float ndc_x = NDC_RANGE * jitter.x / static_cast<float>(width);
        const float ndc_y = -NDC_RANGE * jitter.y / static_cast<float>(height);
        // clip.x += ndc_x * clip.w、clip.y += ndc_y * clip.w（w で割ったあとに NDC でちょうどずれる）。
        for (auto& row : projection.m)
        {
            row[0] += ndc_x * row[3];
            row[1] += ndc_y * row[3];
        }
        return projection;
    }
}
