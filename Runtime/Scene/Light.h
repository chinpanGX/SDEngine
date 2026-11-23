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
    // Range、Spot Angle は、光の機能を作るときに足す。
    struct Light
    {
        bool enabled = true;
        LightType type = LightType::Directional;
        Color color{1.0f, 1.0f, 1.0f, 1.0f};
        float intensity = 1.0f;
        ShadowType shadow_type = ShadowType::NoShadows;
    };
}
