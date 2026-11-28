#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <vector>

#include <doctest/doctest.h>

#include "Common/GpuTestContext.h"
#include "Common/Tolerances.h"
#include "Core/Log.h"

namespace
{
    constexpr uint32_t CUBE_SIZE = 16;

    struct Vec3d
    {
        double x, y, z;
    };

    // Shaders/Sh9.hlsli の CubeTexelDirection と同じ面の並び（+X, -X, +Y, -Y, +Z, -Z）。テストの期待値用に独立に書く。
    Vec3d TexelDirection(uint32_t face, uint32_t x, uint32_t y, double* solid_angle)
    {
        const double u = (x + 0.5) / CUBE_SIZE * 2.0 - 1.0;
        const double v = (y + 0.5) / CUBE_SIZE * 2.0 - 1.0;
        Vec3d d{};
        switch (face)
        {
        case 0:
            d = {1, -v, -u};
            break;
        case 1:
            d = {-1, -v, u};
            break;
        case 2:
            d = {u, 1, v};
            break;
        case 3:
            d = {u, -1, -v};
            break;
        case 4:
            d = {u, -v, 1};
            break;
        default:
            d = {-u, -v, -1};
            break;
        }
        const double length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        const double texel = 2.0 / CUBE_SIZE;
        *solid_angle = texel * texel / std::pow(1.0 + u * u + v * v, 1.5);
        return {d.x / length, d.y / length, d.z / length};
    }

    std::array<double, 9> Basis(const Vec3d& d)
    {
        return {0.282095,
                0.488603 * d.y,
                0.488603 * d.z,
                0.488603 * d.x,
                1.092548 * d.x * d.y,
                1.092548 * d.y * d.z,
                0.315392 * (3.0 * d.z * d.z - 1.0),
                1.092548 * d.x * d.z,
                0.546274 * (d.x * d.x - d.y * d.y)};
    }

    // l=0、1、2 の成分をすべて含む既知の放射輝度。
    std::array<float, 3> AnalyticRadiance(const Vec3d& d)
    {
        return {static_cast<float>(1.0 + 0.5 * d.y + 0.3 * d.x * d.z),
                static_cast<float>(0.8 + 0.4 * d.z + 0.2 * (d.x * d.x - d.y * d.y)),
                static_cast<float>(0.5 + 0.6 * d.x + 0.25 * (3.0 * d.z * d.z - 1.0))};
    }
}

TEST_CASE("SH9 projected on the GPU matches the CPU reference per coefficient")
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    struct Float4
    {
        float x, y, z, w;
    };
    std::vector<Float4> cube;
    std::array<std::array<double, 3>, 9> expected{};
    for (uint32_t face = 0; face < 6; ++face)
    {
        for (uint32_t y = 0; y < CUBE_SIZE; ++y)
        {
            for (uint32_t x = 0; x < CUBE_SIZE; ++x)
            {
                double solid_angle = 0.0;
                const Vec3d d = TexelDirection(face, x, y, &solid_angle);
                const auto radiance = AnalyticRadiance(d);
                cube.push_back({radiance[0], radiance[1], radiance[2], 0.0f});
                const auto basis = Basis(d);
                for (size_t i = 0; i < 9; ++i)
                {
                    for (size_t c = 0; c < 3; ++c)
                    {
                        expected[i][c] += radiance[c] * basis[i] * solid_angle;
                    }
                }
            }
        }
    }
    // 出力の個数は入力と同じ（ヘルパーの決まり）。先頭の 9 個だけが係数。
    const std::vector<Float4> actual = SDEngine::Tests::RunComputeAndReadBack<Float4>(gpu, "ProjectSh9.hlsl", cube);
    REQUIRE(actual.size() == cube.size());
    double max_error = 0.0;
    for (size_t i = 0; i < 9; ++i)
    {
        max_error = std::max({max_error, std::abs(actual[i].x - expected[i][0]), std::abs(actual[i].y - expected[i][1]),
                              std::abs(actual[i].z - expected[i][2])});
    }
    SDEngine::LogInfo(std::format("SH9 max absolute error: {0:e} (cube {1}x{1})", max_error, CUBE_SIZE));
    CHECK(max_error <= SDEngine::Tests::GetTolerance("sh9_coefficient"));
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}
