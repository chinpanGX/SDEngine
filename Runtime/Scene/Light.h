#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 光の種類。値は Unity の LightType と同じ（YAML の m_Type）。Inspector の並びは Directional、Point、Spot。
    enum class LightType : int32_t
    {
        Spot = 0,
        Directional = 1,
        Point = 2,
    };

    // 影の種類（12_描画 の Shadow Type。Unity の名前と同じ）。
    enum class ShadowType : int32_t
    {
        NoShadows = 0,
        SoftShadows = 1,
    };

    // 光（D-ECS-05。データだけ）。intensity は物理単位（D-CNV-04。Directional は lux、Point と Spot は lm）。
    // range、spot_angle、inner_spot_angle は Point と Spot のときだけ使う（既定値は Unity と同じ。FR-RND-03）。
    // inner_spot_angle は描くとき spot_angle 以下に切る。
    struct Light
    {
        bool enabled = true;
        LightType type = LightType::Directional;
        // Unity の Light の Inspector と同じ並び（Type の下に Range と Spot の角度）。
        float range = 10.0f;
        float spot_angle = 30.0f;
        float inner_spot_angle = 21.80208f;
        Color color{1.0f, 1.0f, 1.0f, 1.0f};
        float intensity = 1.0f;
        ShadowType shadow_type = ShadowType::NoShadows;
        // Soft Shadows のときだけ使う。Unity の Light と同じ既定値（1）と範囲（0 から 10。FR-RND-04）。
        float depth_bias = 1.0f;
        float normal_bias = 1.0f;
    };
}
