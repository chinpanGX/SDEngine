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
    // radius）（D-VOL-12）。profile は、Profile の GUID（ハイフンなし、小文字の 16 進数 32 桁。FR-PRJ-05、D-VOL-11）。
    // パスは AssetRegistry::FindPath で引く。空は割り当て無し。priority は Unity の Volume と同じく float。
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
