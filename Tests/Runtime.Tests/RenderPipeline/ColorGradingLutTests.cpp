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

#include "RenderPipeline/ColorGradingLutReference.h"

// Color Grading の 32^3 LUT を GPU で焼いた値と、CPU の参照の比較（FR-PP-01、D-PP-02）。

namespace
{
    using namespace SDEngine;
    namespace Rhi = RenderHardwareInterface;
    using RenderPipeline::ColorGradingLut;
    using RenderPipeline::ColorGradingParameters;

    float HalfToFloatValue(uint16_t half)
    {
        const uint32_t sign = (half >> 15) & 1u;
        const uint32_t exponent = (half >> 10) & 0x1Fu;
        const uint32_t mantissa = half & 0x3FFu;
        float value = 0.0f;
        if (exponent == 0)
        {
            value = std::ldexp(static_cast<float>(mantissa), -24);
        }
        else if (exponent == 31)
        {
            value = mantissa == 0 ? INFINITY : NAN;
        }
        else
        {
            value = std::ldexp(static_cast<float>(mantissa | 0x400u), static_cast<int>(exponent) - 25);
        }
        return sign != 0 ? -value : value;
    }

    // LUT を焼いて、全テクセルを読み戻す（RGBA の float。x が最も速い順）。
    std::vector<float> BakeAndRead(SDEngine::Tests::GpuTestContext& gpu, ColorGradingLut& lut,
                                   const ColorGradingParameters& parameters, uint64_t stack_hash, bool expect_baked)
    {
        Rhi::Device& device = gpu.GetDevice();
        const uint32_t size = ColorGradingLut::SIZE;
        const uint32_t row_pitch = (size * 8 + 255u) & ~255u;
        const auto readback =
            Rhi::ReadbackBuffer::CreateForBuffer(device, static_cast<uint64_t>(row_pitch) * size * size);
        REQUIRE(readback.has_value());

        const auto commands = Rhi::CommandList::Create(device);
        REQUIRE(commands.has_value());
        REQUIRE((*commands)->Begin().has_value());
        (*commands)->SetDescriptorHeaps(gpu.GetHeap());
        CHECK(lut.Bake(**commands, gpu.GetHeap(), gpu.GetRootSignature(), parameters, stack_hash) == expect_baked);
        (*commands)->CopyTextureToReadback(lut.GetTexture(), **readback);
        REQUIRE((*commands)->End().has_value());
        REQUIRE(device.ExecuteAndWait(**commands).has_value());

        const auto bytes = (*readback)->Read();
        REQUIRE(bytes.has_value());
        std::vector<float> result;
        result.reserve(static_cast<size_t>(size) * size * size * 4);
        for (uint32_t z = 0; z < size; ++z)
        {
            for (uint32_t y = 0; y < size; ++y)
            {
                for (uint32_t x = 0; x < size; ++x)
                {
                    const size_t offset = (static_cast<size_t>(z) * size + y) * row_pitch + static_cast<size_t>(x) * 8;
                    for (uint32_t channel = 0; channel < 4; ++channel)
                    {
                        uint16_t half = 0;
                        std::memcpy(&half, bytes->data() + offset + channel * 2, sizeof(half));
                        result.push_back(HalfToFloatValue(half));
                    }
                }
            }
        }
        return result;
    }

    void CheckAgainstReference(const std::vector<float>& texels, const ColorGradingParameters& parameters,
                               const char* label, bool display_range_only = false)
    {
        const uint32_t size = ColorGradingLut::SIZE;
        const float tolerance = static_cast<float>(SDEngine::Tests::GetTolerance("color_grading_lut")) / 255.0f;
        float worst = 0.0f;
        for (uint32_t z = 0; z < size; ++z)
        {
            for (uint32_t y = 0; y < size; ++y)
            {
                for (uint32_t x = 0; x < size; ++x)
                {
                    const Float3 expected = SDEngine::Tests::ColorGradingReference(
                        parameters, {static_cast<float>(x) / (size - 1), static_cast<float>(y) / (size - 1),
                                     static_cast<float>(z) / (size - 1)});
                    // 上限の無い出力（AgX は FR-PP-07 まで None と同じ）は、half の精度が絶対誤差で足りなくなる 1
                    // を超える値を外す。
                    if (display_range_only && std::max(expected.x, std::max(expected.y, expected.z)) > 1.0f)
                    {
                        continue;
                    }
                    const size_t index = ((static_cast<size_t>(z) * size + y) * size + x) * 4;
                    worst = std::max(worst, std::abs(texels[index] - expected.x));
                    worst = std::max(worst, std::abs(texels[index + 1] - expected.y));
                    worst = std::max(worst, std::abs(texels[index + 2] - expected.z));
                }
            }
        }
        SDEngine::LogInfo(std::string(label) + ": max abs error " + std::to_string(worst * 255.0f) +
                          " / 255 (tolerance " + std::to_string(tolerance * 255.0f) + ")");
        CHECK(worst <= tolerance);
    }
}

TEST_CASE("color grading LUT matches the CPU reference")
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    auto lut = ColorGradingLut::Create(gpu.GetDevice(), gpu.GetHeap(), gpu.GetRootSignature(), gpu.GetCompiler(),
                                       gpu.GetShaderPath(""));
    REQUIRE(lut.has_value());

    ColorGradingParameters pbr;
    pbr.tonemapping_mode = 4;
    CheckAgainstReference(BakeAndRead(gpu, **lut, pbr, 1, true), pbr, "PBR Neutral");

    ColorGradingParameters graded;
    graded.tonemapping_mode = 2;
    graded.lms_balance[0] = 1.05f;
    graded.lms_balance[2] = 0.92f;
    graded.contrast = 1.3f;
    graded.color_filter[1] = 0.9f;
    graded.color_filter[2] = 0.8f;
    graded.hue_shift = 20.0f / 360.0f;
    graded.saturation = 1.3f;
    CheckAgainstReference(BakeAndRead(gpu, **lut, graded, 2, true), graded, "ACES graded");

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
    BakeAndRead(gpu, **lut, parameters, 1, true);
    CHECK((*lut)->GetBakeCount() == 1);
    BakeAndRead(gpu, **lut, parameters, 1, false);
    CHECK((*lut)->GetBakeCount() == 1);
    parameters.saturation = 1.2f;
    BakeAndRead(gpu, **lut, parameters, 2, true);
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
        CheckAgainstReference(BakeAndRead(gpu, **lut, defaults, ++hash, true), defaults,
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
        CheckAgainstReference(BakeAndRead(gpu, **lut, edge, ++hash, true), edge,
                              (std::string(mode.name) + " edge").c_str(), mode.mode == 3);
    }
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}
