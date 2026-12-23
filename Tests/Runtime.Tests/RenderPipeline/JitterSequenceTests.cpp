#include <cmath>
#include <cstdint>

#include <doctest/doctest.h>

#include "Core/Math.h"
#include "RenderPipeline/TemporalAA/JitterSequence.h"
#include "RenderPipeline/TemporalAA/TemporalHistory.h"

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

// ジッタの列が Halton(2, 3) の先頭 8 点の繰り返しと完全一致する。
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

TEST_CASE("the upscale jitter sequence grows with the output to input area ratio")
{
    using SDEngine::RenderPipeline::GetUpscaleJitterSequenceLength;
    CHECK(GetUpscaleJitterSequenceLength(640, 360, 640, 360) == 8);
    CHECK(GetUpscaleJitterSequenceLength(480, 270, 640, 360) == 60); // 8 * 16 / 9 = 14.2 を切り上げて 15
    CHECK(GetUpscaleJitterSequenceLength(320, 180, 640, 360) == 128);
    CHECK(GetUpscaleJitterSequenceLength(0, 0, 640, 360) == 8);
    CHECK(GetUpscaleJitterSequenceLength(640, 360, 320, 180) == 8);
}

TEST_CASE("GetHaltonJitter repeats after the given sequence length")
{
    constexpr uint32_t SEQUENCE_LENGTH = 60;
    constexpr float TOLERANCE = 1e-6f;
    // フレーム 8 は Halton 列の 9 番目。8 点の繰り返しなら 1 番目に戻って (0, -1/6) になる。
    const SDEngine::Float2 ninth = SDEngine::RenderPipeline::GetHaltonJitter(8, SEQUENCE_LENGTH);
    CHECK(std::abs(ninth.x - 1.0f / 16.0f) <= TOLERANCE);
    CHECK(std::abs(ninth.y - (1.0f / 27.0f - 0.5f)) <= TOLERANCE);
    const SDEngine::Float2 first = SDEngine::RenderPipeline::GetHaltonJitter(0, SEQUENCE_LENGTH);
    const SDEngine::Float2 repeated = SDEngine::RenderPipeline::GetHaltonJitter(SEQUENCE_LENGTH, SEQUENCE_LENGTH);
    CHECK(repeated.x == first.x); // 完全一致
    CHECK(repeated.y == first.y);
}

TEST_CASE("the accumulated frame count restarts when the temporal history is invalidated")
{
    SDEngine::RenderPipeline::TemporalHistory history;
    constexpr uint32_t EXPECTED_ACCUMULATED[] = {1, 2, 3, 1, 2};
    constexpr uint32_t INVALIDATE_BEFORE = 3; // この回の前に履歴を捨てる
    for (uint32_t i = 0; i < 5; ++i)
    {
        if (i == INVALIDATE_BEFORE)
        {
            history.valid = false;
        }
        history.Advance();
        CHECK(history.accumulated_frames == EXPECTED_ACCUMULATED[i]);
        CHECK(history.frame_index == i + 1); // ジッタの列の番号は、履歴を捨てても戻らない
        CHECK(history.valid);
        CHECK(history.write_index == (i + 1) % 2);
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
