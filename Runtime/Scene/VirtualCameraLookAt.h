#pragma once

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // Cinemachine の Hard Look At に当たる。仮想カメラに付けると、CameraMotionSystem が
    // Look At Target の位置 + look_at_offset へ向ける（上は +Y、ロールなし）。
    struct VirtualCameraLookAt
    {
        Vector3 look_at_offset;
    };
}
