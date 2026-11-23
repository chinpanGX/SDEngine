#include <algorithm>
#include <cmath>
#include <format>
#include <ranges>
#include <vector>

#include <doctest/doctest.h>

#include "Common/GpuTestContext.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "RenderPipeline/LensDistortionReference.h"

// FR-PP-02: Lens Distortion の UV の変換は、GPU と CPU
// の位置の誤差を測って記録するだけで、合否に使わない（D-PP-07、40_検証 §3.7）。
TEST_CASE("lens distortion UV on the GPU is measured against the CPU reference") // FR-PP-02 受け入れ条件
{
    using namespace SDEngine::Tests;
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const std::vector<LensDistortionValues> inputs = MakeDistortionTestPoints();
    const std::vector<SDEngine::Float2> gpu_values =
        RunComputeAndReadBack<SDEngine::Float2>(gpu, "LensDistortionReadback.hlsl", inputs);
    REQUIRE(gpu_values.size() == inputs.size());
    float max_error = 0.0f;
    for (const auto& [input, gpu_value] : std::views::zip(inputs, gpu_values))
    {
        const SDEngine::Float2 cpu_value = DistortUvReference(input);
        max_error = std::max({max_error, std::abs(gpu_value.x - cpu_value.x), std::abs(gpu_value.y - cpu_value.y)});
    }
    SDEngine::LogInfo(std::format("lens distortion max position error: {:e}", max_error));
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("lens distortion reference keeps the center fixed and moves other points") // FR-PP-02
{
    using namespace SDEngine::Tests;
    LensDistortionValues values;
    values.point[0] = 0.5f;
    values.point[1] = 0.5f;
    values.intensity = 0.5f;
    CHECK(DistortUvReference(values).x == doctest::Approx(0.5f));
    values.point[0] = 0.9f;
    CHECK(DistortUvReference(values).x != doctest::Approx(0.9f));
}
