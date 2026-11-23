#include "pch.h"

#include "RenderPipeline/Exposure.h"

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
}
