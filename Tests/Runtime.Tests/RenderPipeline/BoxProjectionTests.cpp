#include <algorithm>
#include <cmath>
#include <format>
#include <vector>

#include <doctest/doctest.h>

#include "Common/GpuTestContext.h"
#include "Common/Tolerances.h"
#include "Core/Log.h"
#include "Core/Math.h"

namespace
{
    // Shaders/BoxProjectionReadback.hlsl の BoxProjectionCase と同じ並び。
    struct BoxProjectionCase
    {
        SDEngine::Float3 position;
        SDEngine::Float3 direction;
        SDEngine::Float3 box_center;
        SDEngine::Float3 box_size;
        SDEngine::Float3 probe_position;
    };
    static_assert(sizeof(BoxProjectionCase) == 60);

    // CPU 参照:
    // レイが箱から出る点を、軸ごとに解いて求める（箱の中の位置から出るレイ）。テストの期待値で、ランタイムには入れない。
    SDEngine::Float3 BoxProjectionReference(const BoxProjectionCase& c)
    {
        const double p[3] = {c.position.x, c.position.y, c.position.z};
        const double d[3] = {c.direction.x, c.direction.y, c.direction.z};
        const double center[3] = {c.box_center.x, c.box_center.y, c.box_center.z};
        const double size[3] = {c.box_size.x, c.box_size.y, c.box_size.z};
        double exit_distance = 1e300;
        for (int axis = 0; axis < 3; ++axis)
        {
            if (d[axis] == 0.0)
            {
                continue;
            }
            const double plane = center[axis] + (d[axis] > 0.0 ? 0.5 : -0.5) * size[axis];
            exit_distance = std::min(exit_distance, (plane - p[axis]) / d[axis]);
        }
        return {static_cast<float>(p[0] + d[0] * exit_distance - c.probe_position.x),
                static_cast<float>(p[1] + d[1] * exit_distance - c.probe_position.y),
                static_cast<float>(p[2] + d[2] * exit_distance - c.probe_position.z)};
    }

    std::vector<BoxProjectionCase> MakeBoxProjectionCases()
    {
        using SDEngine::Float3;
        std::vector<BoxProjectionCase> cases;
        const Float3 center = {1.0f, 2.0f, -3.0f};
        const Float3 size = {10.0f, 6.0f, 8.0f};
        const Float3 positions[] = {{1, 2, -3}, {-2, 1, -1}, {4, 4, -6}, {0.5f, 2.5f, -3.5f}};
        const Float3 directions[] = {{1, 0, 0},     {0, 1, 0},           {0, 0, -1},   {1, 1, 1},
                                     {-1, 0.5f, 2}, {0.3f, -0.9f, 0.1f}, {-1, -1, -1}, {0, 0.7f, -0.7f}};
        const Float3 probes[] = {{1, 2, -3}, {0, 0, 0}};
        for (const Float3& position : positions)
        {
            for (const Float3& direction : directions)
            {
                for (const Float3& probe : probes)
                {
                    const float length =
                        std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
                    cases.push_back({position,
                                     {direction.x / length, direction.y / length, direction.z / length},
                                     center,
                                     size,
                                     probe});
                }
            }
        }
        return cases;
    }
}

TEST_CASE("Box Projection on the GPU matches the analytic ray-box intersection within 1e-5") // FR-RND-05 受け入れ条件 3
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    const std::vector<BoxProjectionCase> cases = MakeBoxProjectionCases();
    const std::vector<SDEngine::Float3> actual =
        SDEngine::Tests::RunComputeAndReadBack<SDEngine::Float3>(gpu, "BoxProjectionReadback.hlsl", cases);
    REQUIRE(actual.size() == cases.size());
    float max_error = 0.0f;
    for (size_t i = 0; i < cases.size(); ++i)
    {
        const SDEngine::Float3 expected = BoxProjectionReference(cases[i]);
        max_error = std::max({max_error, std::abs(actual[i].x - expected.x), std::abs(actual[i].y - expected.y),
                              std::abs(actual[i].z - expected.z)});
    }
    SDEngine::LogInfo(std::format("box projection max absolute error: {:e}", max_error));
    CHECK(max_error <= SDEngine::Tests::GetTolerance("box_projection"));
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}

#include "RenderPipeline/ReflectionProbeData.h"

TEST_CASE(
    "SelectReflectionProbe picks the smallest containing box, earlier on ties, none outside") // FR-RND-05 決めたこと 7
{
    using SDEngine::RenderPipeline::ReflectionProbeData;
    const std::vector<ReflectionProbeData> probes = {{.box_center = {0, 0, 0}, .box_size = {10, 10, 10}},
                                                     {.box_center = {0, 0, 0}, .box_size = {4, 4, 4}},
                                                     {.box_center = {0, 0, 0}, .box_size = {4, 4, 4}},
                                                     {.box_center = {20, 0, 0}, .box_size = {2, 2, 2}}};
    const auto inner = SDEngine::RenderPipeline::SelectReflectionProbe(probes, {1, 1, 1});
    REQUIRE(inner.has_value());
    CHECK(inner->index == 1);
    CHECK(inner->weight == 1.0f);
    const auto outer = SDEngine::RenderPipeline::SelectReflectionProbe(probes, {4, 0, 0});
    REQUIRE(outer.has_value());
    CHECK(outer->index == 0);
    CHECK_FALSE(SDEngine::RenderPipeline::SelectReflectionProbe(probes, {0, 50, 0}).has_value());
}
