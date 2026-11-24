#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/GpuTestContext.h"
#include "Common/Tolerances.h"
#include "Core/Log.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/PostProcess/ColorGradingLut.h"

#include "RenderPipeline/ColorGradingTestUtilities.h"

// Color Grading の 32^3 LUT を GPU で焼いた値と、CPU の参照の比較（FR-PP-01、D-PP-02）。

namespace
{
    using namespace SDEngine;
    namespace Rhi = RenderHardwareInterface;
    using RenderPipeline::ColorGradingLut;
    using RenderPipeline::ColorGradingParameters;

    using SDEngine::Tests::BakeColorGradingLutAndReadBack;
    using SDEngine::Tests::CheckColorGradingAgainstReference;
}

TEST_CASE("color grading LUT matches the CPU reference")
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    auto lut = ColorGradingLut::Create(gpu.GetDevice(), gpu.GetHeap(), gpu.GetRootSignature(), gpu.GetCompiler(),
                                       gpu.GetShaderPath(""));
    REQUIRE(lut.has_value());

    ColorGradingParameters pbr;
    pbr.tonemapping_mode = 4;
    CheckColorGradingAgainstReference(BakeColorGradingLutAndReadBack(gpu, **lut, pbr, 1, true), pbr, "PBR Neutral");

    ColorGradingParameters graded;
    graded.tonemapping_mode = 2;
    graded.lms_balance[0] = 1.05f;
    graded.lms_balance[2] = 0.92f;
    graded.contrast = 1.3f;
    graded.color_filter[1] = 0.9f;
    graded.color_filter[2] = 0.8f;
    graded.hue_shift = 20.0f / 360.0f;
    graded.saturation = 1.3f;
    CheckColorGradingAgainstReference(BakeColorGradingLutAndReadBack(gpu, **lut, graded, 2, true), graded,
                                      "ACES graded");

    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("color grading LUT is baked again only when the parameters change")
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    auto lut = ColorGradingLut::Create(gpu.GetDevice(), gpu.GetHeap(), gpu.GetRootSignature(), gpu.GetCompiler(),
                                       gpu.GetShaderPath(""));
    REQUIRE(lut.has_value());

    ColorGradingParameters parameters;
    parameters.tonemapping_mode = 1;
    BakeColorGradingLutAndReadBack(gpu, **lut, parameters, 1, true);
    CHECK((*lut)->GetBakeCount() == 1);
    BakeColorGradingLutAndReadBack(gpu, **lut, parameters, 1, false);
    CHECK((*lut)->GetBakeCount() == 1);
    parameters.saturation = 1.2f;
    BakeColorGradingLutAndReadBack(gpu, **lut, parameters, 2, true);
    CHECK((*lut)->GetBakeCount() == 2);
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("color grading LUT matches the CPU reference for Neutral, ACES and AgX")
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    auto lut = ColorGradingLut::Create(gpu.GetDevice(), gpu.GetHeap(), gpu.GetRootSignature(), gpu.GetCompiler(),
                                       gpu.GetShaderPath(""));
    REQUIRE(lut.has_value());

    struct ModeCase
    {
        int mode;
        const char* name;
    };
    const ModeCase modes[] = {{1, "Neutral"}, {2, "ACES"}, {3, "AgX"}};
    uint64_t hash = 100;
    for (const ModeCase& mode : modes)
    {
        ColorGradingParameters defaults;
        defaults.tonemapping_mode = mode.mode;
        CheckColorGradingAgainstReference(BakeColorGradingLutAndReadBack(gpu, **lut, defaults, ++hash, true), defaults,
                                          (std::string(mode.name) + " default").c_str(), mode.mode == 3);

        ColorGradingParameters edge;
        edge.tonemapping_mode = mode.mode;
        edge.lms_balance[0] = 0.5f;
        edge.lms_balance[2] = 1.6f;
        edge.contrast = 1.5f;
        edge.color_filter[0] = 0.0f;
        edge.color_filter[1] = 1.0f;
        edge.color_filter[2] = 1.0f;
        edge.hue_shift = 0.5f;
        edge.saturation = 0.0f;
        CheckColorGradingAgainstReference(BakeColorGradingLutAndReadBack(gpu, **lut, edge, ++hash, true), edge,
                                          (std::string(mode.name) + " edge").c_str(), mode.mode == 3);
    }
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}
