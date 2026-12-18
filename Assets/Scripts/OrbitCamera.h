#pragma once

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 再生中に、キャラクターを中心に回るカメラの操作。仮想カメラ（VirtualCamera）と、回すコンポーネント
    // （VirtualCameraOrbit）と Transform を持つエンティティに付ける。右ドラッグとホイールを、回すコンポーネントの
    // 軸に渡す。中心の高さは、回すコンポーネントの Target Offset で決める。
    // 回す角度、距離の範囲などの暫定値は項目にせず、OrbitSettings（OrbitCameraMath.h）の 1 か所に置く。
    struct OrbitCamera
    {
        // 中心にするエンティティ。空なら、Hierarchy の順で最初の Animator を持つエンティティ。
        EntityRef target;
    };
}
