#include <algorithm>
#include <cmath>
#include <format>
#include <ranges>
#include <vector>

#include <doctest/doctest.h>

#include "Common/GpuTestContext.h"
#include "Common/Tolerances.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "RenderPipeline/PbrNeutralReference.h"

namespace
{
    using SDEngine::Float3;

    // 0 から 64 まで（対数に近い間隔）の灰、原色、彩度の高い色、暗い色（offset の式が変わる 0.08 の前後）。
    std::vector<Float3> MakeHdrSweep()
    {
        std::vector<float> levels = {0.0f,  0.01f, 0.04f, 0.07f, 0.08f, 0.09f, 0.18f, 0.5f,  0.75f,
                                     0.76f, 0.8f,  1.0f,  2.0f,  4.0f,  8.0f,  16.0f, 32.0f, 64.0f};
        std::vector<Float3> colors;
        for (const float level : levels)
        {
            colors.push_back({level, level, level});
            colors.push_back({level, 0.0f, 0.0f});
            colors.push_back({0.0f, level, 0.0f});
            colors.push_back({0.0f, 0.0f, level});
            colors.push_back({level, level * 0.5f, 0.0f});
            colors.push_back({level, 0.1f * level, 0.9f * level});
            colors.push_back({0.2f * level, level, 0.05f * level});
        }
        return colors;
    }

    // 8 ビットの差（1/255 を単位にした値）。丸める前の float で比べる。
    float MaxChannelDifference(const Float3& a, const Float3& b)
    {
        return 255.0f * std::max({std::abs(a.x - b.x), std::abs(a.y - b.y), std::abs(a.z - b.z)});
    }
}

TEST_CASE("PBR Neutral on the GPU matches the Khronos sample within 2/255") // FR-RND-02 受け入れ条件 1
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    const std::vector<Float3> inputs = MakeHdrSweep();
    const std::vector<Float3> gpu_values =
        SDEngine::Tests::RunComputeAndReadBack<Float3>(gpu, "ToneMapTest.hlsl", inputs);
    REQUIRE(gpu_values.size() == inputs.size());
    float max_error = 0.0f;
    for (const auto& [input, gpu_value] : std::views::zip(inputs, gpu_values))
    {
        max_error = std::max(max_error, MaxChannelDifference(gpu_value, SDEngine::Tests::PbrNeutralReference(input)));
    }
    SDEngine::LogInfo(std::format("PBR Neutral max error: {} (1/255)", max_error));
    CHECK(max_error <= SDEngine::Tests::GetTolerance("pbr_neutral")); // 2/255
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("PBR Neutral reference keeps dark values and compresses bright ones")
{
    using SDEngine::Tests::PbrNeutralReference;
    // 黒は黒のまま。暗い灰は offset 引かれるだけ（peak が start_compression 未満）。
    const Float3 black = PbrNeutralReference({0.0f, 0.0f, 0.0f});
    CHECK(black.x == doctest::Approx(0.0f));
    // どんなに明るくても 1 を超えない。
    const Float3 bright = PbrNeutralReference({64.0f, 64.0f, 64.0f});
    CHECK(bright.x <= 1.0f);
    CHECK(bright.x > 0.95f);
}
