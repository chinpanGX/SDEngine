#pragma once

#include <cstdint>
#include <string>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    enum class VolumeMode : int32_t
    {
        Global = 0,
        Local = 1,
    };

    enum class VolumeShape : int32_t
    {
        Box = 0,
        Sphere = 1,
    };

    // Volume（D-VOL-05。データだけ）。Local の形状は、ローカル空間の Box（center と size）か Sphere（center と
    // radius）（D-VOL-12）。Profile は、GUID と .meta（FR-PRJ-05）ができるまで、ファイルのパスで指す（D-VOL-11）。
    // priority は Unity の Volume と同じく float。
    struct Volume
    {
        bool enabled = true;
        VolumeMode mode = VolumeMode::Global;
        VolumeShape shape = VolumeShape::Box;
        float blend_distance = 0.0f;
        float weight = 1.0f;
        float priority = 0.0f;
        std::string profile;
        Vector3 center;
        Vector3 size{1.0f, 1.0f, 1.0f};
        float radius = 0.5f;
    };
}
