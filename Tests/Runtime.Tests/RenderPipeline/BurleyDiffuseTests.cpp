#include <algorithm>
#include <cmath>
#include <format>
#include <vector>

#include <doctest/doctest.h>

#include "Common/BurleyReference.h"
#include "Common/GpuTestContext.h"
#include "Core/Log.h"

namespace
{
    // Shaders/BurleyDiffuseReadback.hlsl の BurleyCase と同じ並び。
    struct BurleyCase
    {
        float n_dot_v;
        float n_dot_l;
        float l_dot_h;
        float perceptual_roughness;
    };
    static_assert(sizeof(BurleyCase) == 16);

    // 受け入れ条件の許容差（FR-RND-09）。
    constexpr double BURLEY_TOLERANCE = 1e-4;

    // NdotV、NdotL、LdotH を 0.05 から 1 まで 8 段、粗さを 0 から 1 まで 5 段（2560 点）。
    std::vector<BurleyCase> MakeBurleyCases()
    {
        std::vector<BurleyCase> cases;
        const auto cosine = [](int i) { return 0.05f + 0.95f * static_cast<float>(i) / 7.0f; };
        for (int v = 0; v < 8; ++v)
        {
            for (int l = 0; l < 8; ++l)
            {
                for (int h = 0; h < 8; ++h)
                {
                    for (int r = 0; r < 5; ++r)
                    {
                        cases.push_back({cosine(v), cosine(l), cosine(h), static_cast<float>(r) / 4.0f});
                    }
                }
            }
        }
        return cases;
    }
}

TEST_CASE("Burley diffuse on the GPU matches the CPU Burley 2012 reference within 1e-4")
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    const std::vector<BurleyCase> cases = MakeBurleyCases();
    REQUIRE(cases.size() == 2560);
    const std::vector<float> actual =
        SDEngine::Tests::RunComputeAndReadBack<float>(gpu, "BurleyDiffuseReadback.hlsl", cases);
    REQUIRE(actual.size() == cases.size());
    double max_error = 0.0;
    for (size_t i = 0; i < cases.size(); ++i)
    {
        const BurleyCase& c = cases[i];
        const double expected =
            SDEngine::Tests::BurleyDiffuseReference(c.n_dot_v, c.n_dot_l, c.l_dot_h, c.perceptual_roughness);
        max_error = std::max(max_error, std::abs(static_cast<double>(actual[i]) - expected));
    }
    SDEngine::LogInfo(std::format("burley diffuse max absolute error: {:e}", max_error));
    MESSAGE(std::format("burley diffuse max absolute error: {:e}", max_error));
    CHECK(max_error <= BURLEY_TOLERANCE);
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}
