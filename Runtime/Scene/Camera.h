#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    enum class CameraProjection : int32_t
    {
        Perspective = 0,
        Orthographic = 1,
    };

    // カメラ（D-ECS-05。データだけ）。field_of_view は度（縦）。volume_mask は、Volume のエンティティの Layer が
    // 含まれるときだけ、その Volume が効く（13_Volume §3.2）。
    struct Camera
    {
        bool enabled = true;
        CameraProjection projection = CameraProjection::Perspective;
        float field_of_view = 60.0f;
        float near_clip_plane = 0.3f;
        float far_clip_plane = 1000.0f;
        LayerMask volume_mask;
    };
}
