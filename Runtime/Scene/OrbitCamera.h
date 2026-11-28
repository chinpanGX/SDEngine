#pragma once

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 再生中に、キャラクターを中心に回るカメラ（FR-PLAY-03。31 §2）。Camera と Transform を持つエンティティに付ける。
    // 回す角度、距離の範囲などの暫定値は項目にせず、OrbitSettings（OrbitCameraMath.h）の 1 か所に置く。
    struct OrbitCamera
    {
        // 中心にするエンティティ。空なら、Hierarchy の順で最初の Animator を持つエンティティ。
        EntityRef target;
    };
}
