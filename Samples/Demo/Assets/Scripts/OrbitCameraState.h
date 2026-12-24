#pragma once

namespace SDEngine::Scene
{
    // Orbit Camera の再生中の状態（ランタイム専用。保存しない、エディタに送らない）。OrbitCameraSystem が付ける。
    // 今の角度と距離は、回すコンポーネント（VirtualCameraOrbit）の軸が持つ。
    struct OrbitCameraState
    {
        static constexpr bool DIGEST_UNTRACKED = true;

        // 中心が決まった最初のフレームに、カメラの位置から軸の値を求めたか。
        bool initialized = false;
    };
}
