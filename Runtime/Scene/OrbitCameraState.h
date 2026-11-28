#pragma once

#include "Scene/OrbitCameraMath.h"

namespace SDEngine::Scene
{
    // Orbit Camera の今の角度と距離（ランタイム専用。保存しない、エディタに送らない）。OrbitCameraSystem が付ける。
    struct OrbitCameraState
    {
        static constexpr bool DIGEST_UNTRACKED = true;

        OrbitAngles angles;
        // 中心が決まった最初のフレームに、カメラの位置から angles を求めたか。
        bool initialized = false;
    };
}
