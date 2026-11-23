#pragma once

#include "Core/Math.h"
#include "RenderPipeline/PostProcess/ColorGradingParameters.h"

namespace SDEngine::Tests
{
    // Color Grading LUT の CPU の参照実装（FR-PP-01、D-PP-02）。Runtime/Shaders/PostProcess/ColorGradingLut.hlsl の
    // GradeColor を、別に書き起こした。入力は LogC 空間の (R, G, B)（0 から
    // 1）、出力はトーンマップまで済ませた線形の色。 モード 4（PBR Neutral）は PbrNeutralReference を使う。
    [[nodiscard]] Float3 ColorGradingReference(const SDEngine::RenderPipeline::ColorGradingParameters& parameters,
                                               Float3 log_color);
}
