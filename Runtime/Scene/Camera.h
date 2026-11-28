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

    // 背景の種類（D-EDT-39）。Skybox は、空があれば空を描き、無ければ Background Color で塗る。SolidColor は、
    // 空があっても Background Color で塗る。
    enum class CameraBackgroundType : int32_t
    {
        Skybox = 0,
        SolidColor = 1,
    };

    // Anti-aliasing（FR-RND-06。URP の Camera の Anti-aliasing）。値は RenderPipeline::AntiAliasingMode と同じ
    // （RenderExtractSystem がそのまま写す。D-ENG-62 (1)。振り直さない）。
    enum class CameraAntialiasing : int32_t
    {
        None = 0,
        TemporalAntiAliasing = 1,
    };

    // カメラ（D-ECS-05。データだけ）。field_of_view は度（縦）。volume_mask は、Volume のエンティティの Layer が
    // 含まれるときだけ、その Volume が効く（13_Volume §3.2）。
    struct Camera
    {
        bool enabled = true;
        // 背景（D-EDT-39）。background_color はリニアで持つ。露出とトーンマップを通さない表示色として塗る。
        CameraBackgroundType background_type = CameraBackgroundType::Skybox;
        Color background_color = {DEFAULT_CAMERA_BACKGROUND_R, DEFAULT_CAMERA_BACKGROUND_G, DEFAULT_CAMERA_BACKGROUND_B,
                                  1.0f};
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
        // Anti-aliasing（FR-RND-06）。既定は TAA（25_Inspector の Camera の注）。
        CameraAntialiasing antialiasing = CameraAntialiasing::TemporalAntiAliasing;
    };
}
