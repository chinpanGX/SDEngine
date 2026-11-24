#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include <doctest/doctest.h>

#include "Common/GpuTestContext.h"

// Color Lookup（FR-PP-04）の GPU の値と CPU の参照の比較。ストリップは手続きで作り、シェーダ側
// （Runtime/Shaders/ColorLookupReadback.hlsl の ColorLookupFetch）と同じ式にそろえる。

namespace
{
    constexpr uint32_t DIM = 32;
    using Rgb = std::array<float, 3>;
    struct Float4Pod
    {
        float x, y, z, w;
    };

    float Saturate(float v)
    {
        return std::clamp(v, 0.0f, 1.0f);
    }
    float LinearToSrgb(float v)
    {
        return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
    }
    float SrgbToLinear(float v)
    {
        return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
    }

    Rgb Fetch(uint32_t x, uint32_t y)
    {
        const float scale = static_cast<float>(DIM - 1);
        const float r = static_cast<float>(x % DIM) / scale;
        const float b = static_cast<float>(x / DIM) / scale;
        const float g = static_cast<float>(y) / scale;
        return {std::pow(r, 0.8f), std::pow(g, 1.2f) * 0.9f + 0.05f, b * 0.7f + 0.1f * r};
    }

    Rgb Lerp(const Rgb& a, const Rgb& b, float t)
    {
        return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
    }

    Rgb Slice(uint32_t slice, float px, float py)
    {
        const float limit = static_cast<float>(DIM - 1);
        const float bx = std::floor(px);
        const float by = std::floor(py);
        const float fx = px - bx;
        const float fy = py - by;
        const uint32_t lx = static_cast<uint32_t>(bx);
        const uint32_t ly = static_cast<uint32_t>(by);
        const uint32_t hx = static_cast<uint32_t>(std::min(bx + 1.0f, limit));
        const uint32_t hy = static_cast<uint32_t>(std::min(by + 1.0f, limit));
        const Rgb a = Fetch(slice * DIM + lx, ly);
        const Rgb b = Fetch(slice * DIM + hx, ly);
        const Rgb c = Fetch(slice * DIM + lx, hy);
        const Rgb d = Fetch(slice * DIM + hx, hy);
        return Lerp(Lerp(a, b, fx), Lerp(c, d, fx), fy);
    }

    // 参照: 入力は線形。sRGB のガンマ空間でストリップを引き、contribution で元の色と混ぜる。
    Rgb ApplyColorLookupReference(const Rgb& color, float contribution)
    {
        const float limit = static_cast<float>(DIM - 1);
        float p[3];
        for (int i = 0; i < 3; ++i)
        {
            p[i] = Saturate(LinearToSrgb(Saturate(color[i]))) * limit;
        }
        const float blue_low = std::floor(p[2]);
        const uint32_t s0 = static_cast<uint32_t>(blue_low);
        const uint32_t s1 = static_cast<uint32_t>(std::min(blue_low + 1.0f, limit));
        const Rgb graded = Lerp(Slice(s0, p[0], p[1]), Slice(s1, p[0], p[1]), p[2] - blue_low);
        Rgb out{};
        for (int i = 0; i < 3; ++i)
        {
            const float source = Saturate(color[i]);
            out[i] = source + (SrgbToLinear(graded[i]) - source) * contribution;
        }
        return out;
    }
}

TEST_CASE("color lookup GPU matches the CPU reference")
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    std::vector<Float4Pod> inputs;
    const float values[] = {0.0f, 0.02f, 0.18f, 0.5f, 0.9f, 1.0f, 2.0f};
    for (float r : values)
    {
        for (float g : {0.05f, 0.4f, 1.0f})
        {
            for (float b : {0.0f, 0.3f, 0.77f})
            {
                inputs.push_back({r, g, b, 1.0f});
            }
        }
    }
    inputs.push_back({0.3f, 0.5f, 0.7f, 0.0f});
    inputs.push_back({0.3f, 0.5f, 0.7f, 0.4f});

    const auto outputs = SDEngine::Tests::RunComputeAndReadBack<Float4Pod>(gpu, "ColorLookupReadback.hlsl", inputs);
    REQUIRE(outputs.size() == inputs.size());
    float largest = 0.0f;
    for (size_t i = 0; i < inputs.size(); ++i)
    {
        const Rgb expected = ApplyColorLookupReference({inputs[i].x, inputs[i].y, inputs[i].z}, inputs[i].w);
        largest = std::max({largest, std::abs(outputs[i].x - expected[0]), std::abs(outputs[i].y - expected[1]),
                            std::abs(outputs[i].z - expected[2])});
    }
    CHECK(largest < 2.0f / 255.0f);
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("color lookup with contribution 0 returns the saturated input")
{
    const Rgb out = ApplyColorLookupReference({0.25f, 0.5f, 2.0f}, 0.0f);
    CHECK(out[0] == doctest::Approx(0.25f));
    CHECK(out[1] == doctest::Approx(0.5f));
    CHECK(out[2] == doctest::Approx(1.0f));
}
