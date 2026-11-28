#pragma once

#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // Orbit Camera の暫定値（31 §2）。変えるときはここだけを変える。角度は度、長さは m。
    struct OrbitSettings
    {
        // 中心 = Target のルートの位置 + (0, pivot_height, 0)。
        float pivot_height = 1.0f;
        float pitch_min = -10.0f;
        float pitch_max = 80.0f;
        // 右ドラッグ 1 画素で回す角度。
        float degrees_per_pixel = 0.25f;
        float distance_min = 1.0f;
        float distance_max = 10.0f;
        // ホイール 1 ノッチで距離に掛ける値（寄る向き。引く向きは割る）。
        float wheel_factor = 0.9f;
    };

    // 中心から見たカメラの置き方。yaw は +Y 軸まわりで、0 のときカメラは中心の -Z 側にいて +Z を向く。
    // pitch が正のとき、カメラは中心より上にいて見下ろす。
    struct OrbitAngles
    {
        float yaw_degrees = 0.0f;
        float pitch_degrees = 0.0f;
        float distance = 0.0f;
    };

    struct OrbitTransform
    {
        Vector3 position;
        Quaternion rotation;
    };

    // 中心から distance だけ離れ、中心を向く位置と回転（左手系、Y 上。ロールなし）。
    [[nodiscard]] OrbitTransform ComputeOrbitTransform(const Float3& center, const OrbitAngles& angles) noexcept;

    // 今のカメラの位置から、角度と距離を求める。上下の角度と距離は範囲に収める。
    // カメラが中心と同じ位置なら、yaw と pitch は 0。
    [[nodiscard]] OrbitAngles ComputeInitialOrbit(const Float3& camera_position, const Float3& center,
                                                  const OrbitSettings& settings = {}) noexcept;

    // 右ドラッグの移動量（画素）とホイールの量（ノッチ）を足す。操作の向きはここだけで決める:
    // 右へのドラッグ（+x）で yaw が増え、上へのドラッグ（-y）で pitch が増え、正のホイールで寄る。
    // 上下の角度と距離は範囲に収める。左右は収めない。
    [[nodiscard]] OrbitAngles ApplyOrbitInput(const OrbitAngles& angles, Int2 mouse_delta, float wheel_steps,
                                              const OrbitSettings& settings = {}) noexcept;
}
