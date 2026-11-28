#pragma once

#include <cstdint>

#include "Core/PhysicalCamera.h"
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
        // 物理カメラ（FR-RND-02）。絞り N、シャッター速度 t [s]、ISO S。露出（EV100）を決める。
        // 初期値は Unity の Physical Camera の既定と同じ（Core/PhysicalCamera.h）。Exposure のオーバーライド
        // （FR-PP-03）ができたら、その Physical Camera モードに移す。
        float aperture = DEFAULT_CAMERA_APERTURE;
        float shutter_speed = DEFAULT_CAMERA_SHUTTER_SPEED;
        float iso = DEFAULT_CAMERA_ISO;
        // Final パスのディザ（FR-PP-01。URP の Dithering。既定は無効）。
        bool dithering = false;
    };
}
