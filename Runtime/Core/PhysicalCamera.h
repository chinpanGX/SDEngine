#pragma once

namespace SDEngine
{
    // 物理カメラの既定値（Unity の Physical Camera の既定と同じ。FR-RND-02 の決めたこと 4）。
    // Scene::Camera と RenderPipeline::RenderCamera の初期値は、ここの 1 か所から取る。
    // f/16、1/200 s、ISO 200（EV100 は約 14.6。晴れた日の屋外の明るさ）。
    inline constexpr float DEFAULT_CAMERA_APERTURE = 16.0f;
    inline constexpr float DEFAULT_CAMERA_SHUTTER_SPEED = 0.005f;
    inline constexpr float DEFAULT_CAMERA_ISO = 200.0f;

    // カメラの背景の色の既定値（D-EDT-39）。sRGB の (64, 128, 191) をリニアにした値。
    // Scene::Camera と RenderPipeline::RenderCamera の初期値は、ここの 1 か所から取る。
    inline constexpr float DEFAULT_CAMERA_BACKGROUND_R = 0.051269457f;
    inline constexpr float DEFAULT_CAMERA_BACKGROUND_G = 0.2158605f;
    inline constexpr float DEFAULT_CAMERA_BACKGROUND_B = 0.52099556f;
}
