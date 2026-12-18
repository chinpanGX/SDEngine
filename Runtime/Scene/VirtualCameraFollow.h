#pragma once

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // Cinemachine の Follow（Binding Mode は World Space）に当たる。仮想カメラに付けると、
    // CameraMotionSystem が Tracking Target の位置 + follow_offset に置く。
    struct VirtualCameraFollow
    {
        Vector3 follow_offset{0.0f, 0.0f, -10.0f};
        // 軸ごとに、目標の位置に追いつく秒数の目安（世界の軸）。0 は遅れない。
        Vector3 position_damping{1.0f, 1.0f, 1.0f};
    };
}
