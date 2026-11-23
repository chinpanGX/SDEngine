#pragma once

namespace SDEngine
{
    // 物理カメラの既定値（Unity の Physical Camera の既定と同じ。FR-RND-02 の決めたこと 4）。
    // Scene::Camera と RenderPipeline::RenderCamera の初期値は、ここの 1 か所から取る。
    // f/16、1/200 s、ISO 200（EV100 は約 14.6。晴れた日の屋外の明るさ）。
    inline constexpr float DEFAULT_CAMERA_APERTURE = 16.0f;
    inline constexpr float DEFAULT_CAMERA_SHUTTER_SPEED = 0.005f;
    inline constexpr float DEFAULT_CAMERA_ISO = 200.0f;
}
