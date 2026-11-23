#include <cmath>
#include <cstdint>
#include <vector>

#include <doctest/doctest.h>

#include "Core/Math.h"
#include "RenderPipeline/GBufferEncoding.h"

namespace
{
    using SDEngine::Float3;
    using namespace SDEngine::RenderPipeline;

    float Dot(const Float3& a, const Float3& b)
    {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }

    // 球面にほぼ一様に並べた点（黄金角の螺旋）。
    std::vector<Float3> FibonacciSphere(uint32_t count)
    {
        std::vector<Float3> points;
        points.reserve(count);
        constexpr float GOLDEN_ANGLE = 2.39996323f;
        for (uint32_t index = 0; index < count; ++index)
        {
            const float z = 1.0f - 2.0f * (static_cast<float>(index) + 0.5f) / static_cast<float>(count);
            const float radius = std::sqrt(1.0f - z * z);
            const float angle = GOLDEN_ANGLE * static_cast<float>(index);
            points.push_back({radius * std::cos(angle), radius * std::sin(angle), z});
        }
        return points;
    }
}

TEST_CASE("octahedral 24-bit normal encoding round-trips within one quantization step")
{
    for (const Float3 normal : FibonacciSphere(4096))
    {
        const uint32_t packed = EncodeNormalOct24(normal);
        CHECK(packed < (1u << 24));
        const Float3 decoded = DecodeNormalOct24(packed);
        CHECK(Dot(normal, decoded) >= NORMAL_OCT_MIN_COSINE);
    }
}

TEST_CASE("octahedral 24-bit normal encoding keeps the axes and the poles")
{
    const Float3 axes[] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (const Float3 axis : axes)
    {
        CHECK(Dot(axis, DecodeNormalOct24(EncodeNormalOct24(axis))) >= NORMAL_OCT_MIN_COSINE);
    }
}

TEST_CASE("the 24 bits go to the RGB bytes of a R8G8B8A8_UNORM texture without loss")
{
    const uint32_t packed = EncodeNormalOct24({0.36f, -0.48f, 0.8f});
    const uint8_t red = static_cast<uint8_t>(packed >> 16);
    const uint8_t green = static_cast<uint8_t>(packed >> 8);
    const uint8_t blue = static_cast<uint8_t>(packed);
    // UNORM の書き込みと読み込み（/255 と *255 の丸め）を通しても、同じ 24bit に戻る。
    const auto through_unorm = [](uint8_t value) {
        return static_cast<uint32_t>(std::lround(static_cast<float>(value) / 255.0f * 255.0f));
    };
    CHECK(((through_unorm(red) << 16) | (through_unorm(green) << 8) | through_unorm(blue)) == packed);
}

TEST_CASE("the Material Flags use the URP bit assignment and fit in one byte")
{
    CHECK(MATERIAL_FLAG_RECEIVE_SHADOWS_OFF == 1);
    CHECK(MATERIAL_FLAG_SPECULAR_HIGHLIGHTS_OFF == 2);
    CHECK(MATERIAL_FLAG_SUBTRACTIVE_MIXED_LIGHTING == 4);
    CHECK(MATERIAL_FLAG_SPECULAR_SETUP == 8);
    const uint32_t flags = MATERIAL_FLAG_RECEIVE_SHADOWS_OFF | MATERIAL_FLAG_SPECULAR_SETUP;
    CHECK(UnpackMaterialFlags(PackMaterialFlags(flags)) == flags);
}
