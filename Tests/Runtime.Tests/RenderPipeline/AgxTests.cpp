// FR-PP-07 の受け入れ条件 1: AgX を入れた LUT（GPU）を、同じ式の CPU 参照実装と比べる。
// 許容は各チャンネル 2/255（tolerances.json の color_grading_lut。D-PP-08）。
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <doctest/doctest.h>

#include "Common/GpuTestContext.h"
#include "RenderPipeline/ColorGradingTestUtilities.h"
#include "RenderPipeline/PostProcess/ColorGradingLut.h"

namespace
{
    using SDEngine::RenderPipeline::ColorGradingLut;
    using SDEngine::RenderPipeline::ColorGradingParameters;

    constexpr int32_t AGX_MODE = 3; // TonemappingMode::AgX
}

TEST_CASE("AgX LUT matches the CPU reference")
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    auto lut = ColorGradingLut::Create(gpu.GetDevice(), gpu.GetHeap(), gpu.GetRootSignature(), gpu.GetCompiler(),
                                       gpu.GetShaderPath(""));
    REQUIRE(lut.has_value());

    ColorGradingParameters parameters;
    parameters.tonemapping_mode = AGX_MODE;
    const std::vector<float> agx = SDEngine::Tests::BakeColorGradingLutAndReadBack(gpu, **lut, parameters, 1, true);
    SDEngine::Tests::CheckColorGradingAgainstReference(agx, parameters, "AgX default");

    // 色調整を通したあとに AgX が掛かる。
    ColorGradingParameters graded = parameters;
    graded.contrast = 1.3f;
    graded.saturation = 1.2f;
    graded.color_filter[0] = 0.9f;
    graded.lms_balance[2] = 1.1f;
    const std::vector<float> graded_texels =
        SDEngine::Tests::BakeColorGradingLutAndReadBack(gpu, **lut, graded, 2, true);
    SDEngine::Tests::CheckColorGradingAgainstReference(graded_texels, graded, "AgX graded");

    // AgX の出力は表示の範囲（0 〜 1）に収まり、None（そのまま返す）とは違う。
    ColorGradingParameters none;
    const std::vector<float> none_texels = SDEngine::Tests::BakeColorGradingLutAndReadBack(gpu, **lut, none, 3, true);
    REQUIRE(none_texels.size() == agx.size());
    float min_value = 1.0f;
    float max_value = 0.0f;
    float max_difference = 0.0f;
    for (size_t index = 0; index < agx.size(); ++index)
    {
        if (index % 4 == 3) // アルファ
        {
            continue;
        }
        min_value = std::min(min_value, agx[index]);
        max_value = std::max(max_value, agx[index]);
        max_difference = std::max(max_difference, std::abs(agx[index] - none_texels[index]));
    }
    CHECK(min_value >= 0.0f);
    CHECK(max_value <= 1.0f);
    CHECK(max_difference > 0.1f);
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}
