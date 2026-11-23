#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "Core/Math.h"

namespace SDEngine::RenderPipeline
{
    // GBuffer の詰め方の CPU 版。Shaders/GBufferEncoding.hlsli と同じ式を写してあり、往復の確かめと、読み戻した値の
    // 解釈に使う（D-RND-02）。

    // Material Flags（GBuffer0 の A）のビット。URP の GBufferCommon.hlsl の kMaterialFlag* と同じ割り当て。
    // 取得: 2026-11-23、Unity-Technologies/Graphics の master の Packages/com.unity.render-pipelines.universal/
    // ShaderLibrary/GBufferCommon.hlsl（版の印は無い。UnityGBuffer.hlsl は 6.1 で非推奨になり、これを include する）。
    constexpr uint32_t MATERIAL_FLAG_RECEIVE_SHADOWS_OFF = 1;
    constexpr uint32_t MATERIAL_FLAG_SPECULAR_HIGHLIGHTS_OFF = 2;
    constexpr uint32_t MATERIAL_FLAG_SUBTRACTIVE_MIXED_LIGHTING = 4;
    constexpr uint32_t MATERIAL_FLAG_SPECULAR_SETUP = 8;

    // 八面体エンコードの 1 軸あたりのビット数。2 軸で 24bit にして、R8G8B8A8_UNORM の RGB に詰める。
    constexpr uint32_t NORMAL_OCT_BITS = 12;
    constexpr uint32_t NORMAL_OCT_MAX = (1u << NORMAL_OCT_BITS) - 1;
    // 量子化の最悪の角度の誤差から求めた、往復で戻る法線との内積の下限。1 軸の誤差は 0.5 / 4095 * 2 = 2.4e-4、
    // 八面体から球への拡大は最大で sqrt(3) 倍、2 軸の合成で sqrt(2) 倍なので、角度の誤差は 6e-4 ラジアン以下、
    // 内積は 1 - 1.8e-7 以上。float の丸めの余裕を見て 1 - 1e-6 にする。
    constexpr float NORMAL_OCT_MIN_COSINE = 0.999999f;

    namespace Detail
    {
        [[nodiscard]] inline float SignNotZero(float value) noexcept
        {
            return value >= 0.0f ? 1.0f : -1.0f;
        }
    }

    // 単位ベクトルを 24bit（上位 12bit が x、下位 12bit が y）にする。R = 上位 8bit、G = 中位 8bit、B = 下位 8bit。
    [[nodiscard]] inline uint32_t EncodeNormalOct24(const Float3& normal) noexcept
    {
        const float sum = std::abs(normal.x) + std::abs(normal.y) + std::abs(normal.z);
        float x = normal.x / sum;
        float y = normal.y / sum;
        if (normal.z < 0.0f)
        {
            const float folded_x = (1.0f - std::abs(y)) * Detail::SignNotZero(x);
            const float folded_y = (1.0f - std::abs(x)) * Detail::SignNotZero(y);
            x = folded_x;
            y = folded_y;
        }
        const auto quantize = [](float value) {
            const float unit = std::clamp(value * 0.5f + 0.5f, 0.0f, 1.0f);
            return static_cast<uint32_t>(std::lround(unit * static_cast<float>(NORMAL_OCT_MAX)));
        };
        return (quantize(x) << NORMAL_OCT_BITS) | quantize(y);
    }

    [[nodiscard]] inline Float3 DecodeNormalOct24(uint32_t packed) noexcept
    {
        const auto dequantize = [](uint32_t value) {
            return static_cast<float>(value) / static_cast<float>(NORMAL_OCT_MAX) * 2.0f - 1.0f;
        };
        float x = dequantize((packed >> NORMAL_OCT_BITS) & NORMAL_OCT_MAX);
        float y = dequantize(packed & NORMAL_OCT_MAX);
        const float z = 1.0f - std::abs(x) - std::abs(y);
        if (z < 0.0f)
        {
            const float unfolded_x = (1.0f - std::abs(y)) * Detail::SignNotZero(x);
            const float unfolded_y = (1.0f - std::abs(x)) * Detail::SignNotZero(y);
            x = unfolded_x;
            y = unfolded_y;
        }
        const float length = std::sqrt(x * x + y * y + z * z);
        return {x / length, y / length, z / length};
    }

    // Material Flags は 0〜255 の整数を /255 して A に書く（URP の PackGBufferMaterialFlags と同じ）。
    [[nodiscard]] inline uint8_t PackMaterialFlags(uint32_t flags) noexcept
    {
        return static_cast<uint8_t>(flags & 0xFFu);
    }

    [[nodiscard]] inline uint32_t UnpackMaterialFlags(uint8_t packed) noexcept
    {
        return packed;
    }
}
