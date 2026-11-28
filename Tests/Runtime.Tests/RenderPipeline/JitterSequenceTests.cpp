#include <cmath>
#include <cstdint>

#include <doctest/doctest.h>

#include "Core/Math.h"
#include "RenderPipeline/TemporalAA/JitterSequence.h"

namespace
{
    // テストの中で独立に求める Halton 列（整数の割り算だけで作る）。
    double RadicalInverse(uint32_t index, uint32_t base)
    {
        double result = 0.0;
        double fraction = 1.0 / base;
        for (uint32_t i = index; i > 0; i /= base)
        {
            result += (i % base) * fraction;
            fraction /= base;
        }
        return result;
    }

    // ビュー空間の点を射影して、画素の位置（左上が原点、y は下向き）にする。行ベクトル（clip = v * P）。
    SDEngine::Float2 ProjectToPixel(const SDEngine::Matrix4x4& projection, const SDEngine::Float3& point,
                                    uint32_t width, uint32_t height)
    {
        const float v[4] = {point.x, point.y, point.z, 1.0f};
        float clip[4] = {};
        for (int column = 0; column < 4; ++column)
        {
            for (int row = 0; row < 4; ++row)
            {
                clip[column] += v[row] * projection.m[row][column];
            }
        }
        const float ndc_x = clip[0] / clip[3];
        const float ndc_y = clip[1] / clip[3];
        return {(ndc_x * 0.5f + 0.5f) * static_cast<float>(width), (0.5f - ndc_y * 0.5f) * static_cast<float>(height)};
    }
}

// FR-RND-06 受け入れ条件 2: ジッタの列が Halton(2, 3) の先頭 8 点の繰り返しと完全一致する。
TEST_CASE("the jitter sequence matches the first 8 Halton (2, 3) points repeated")
{
    constexpr uint32_t SEQUENCE_LENGTH = 8;
    for (uint32_t frame = 0; frame < SEQUENCE_LENGTH * 3; ++frame)
    {
        const uint32_t index = frame % SEQUENCE_LENGTH + 1; // 0 番目（0, 0）は使わない
        const SDEngine::Float2 expected = {static_cast<float>(RadicalInverse(index, 2) - 0.5),
                                           static_cast<float>(RadicalInverse(index, 3) - 0.5)};
        const SDEngine::Float2 actual = SDEngine::RenderPipeline::GetHaltonJitter(frame);
        CHECK(actual.x == expected.x); // 完全一致
        CHECK(actual.y == expected.y);
    }
}

TEST_CASE("ApplyJitter shifts a projected point by exactly the jitter in pixels")
{
    using namespace SDEngine;
    constexpr uint32_t WIDTH = 1280;
    constexpr uint32_t HEIGHT = 720;
    constexpr float FOV_Y = 1.0471976f;
    constexpr Float2 JITTER = {0.25f, -0.5f};
    constexpr float TOLERANCE_PIXELS = 1e-4f;
    const Matrix4x4 projection =
        MakePerspectiveReverseZ(FOV_Y, static_cast<float>(WIDTH) / static_cast<float>(HEIGHT), 0.1f, 100.0f);
    const Matrix4x4 jittered = RenderPipeline::ApplyJitter(projection, JITTER, WIDTH, HEIGHT);

    // 浮動小数の桁落ちを避けるため、画面の中心に近い点で確かめる（1280 画素の端では float の 1 ulp が 1e-4 に近い）。
    const Float3 points[] = {{0.0f, 0.0f, 5.0f}, {0.05f, -0.03f, 2.0f}, {-0.2f, 0.1f, 40.0f}};
    for (const Float3& point : points)
    {
        const Float2 base = ProjectToPixel(projection, point, WIDTH, HEIGHT);
        const Float2 moved = ProjectToPixel(jittered, point, WIDTH, HEIGHT);
        CHECK(std::abs((moved.x - base.x) - JITTER.x) <= TOLERANCE_PIXELS);
        CHECK(std::abs((moved.y - base.y) - JITTER.y) <= TOLERANCE_PIXELS);
    }
}
