#pragma once

#include <vector>

#include "Core/Math.h"

// FR-PP-02: Lens Distortion の UV の変換の CPU 側の基準（LensDistortion.hlsli の DistortUv と同じ式）。
namespace SDEngine::Tests
{
    // GPU の入力と同じ並び（8 個の float）。point が変換前の UV。
    struct LensDistortionValues
    {
        float point[2] = {0.0f, 0.0f};
        float intensity = 0.0f;
        float x_multiplier = 1.0f;
        float y_multiplier = 1.0f;
        float center[2] = {0.5f, 0.5f};
        float scale = 1.0f;
    };
    static_assert(sizeof(LensDistortionValues) == 8 * sizeof(float));

    [[nodiscard]] Float2 DistortUvReference(const LensDistortionValues& values);

    // 強さ、中心、倍率、Scale を振った点の組。
    [[nodiscard]] std::vector<LensDistortionValues> MakeDistortionTestPoints();
}
