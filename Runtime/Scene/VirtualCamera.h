#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // Cinemachine Camera に当たる仮想カメラ。Camera のエンティティの CameraBrain が、有効な仮想カメラのうち
    // priority の最も高いものの Transform を Camera に写す。同じ priority では、あとで有効になったものを使う。
    // 「有効」は、エンティティの有効（EntityInfo の is_active）で決める。
    struct VirtualCamera
    {
        int32_t priority = 0;
        // 追うエンティティと向くエンティティ。使うのは、仮想カメラに付ける動きのコンポーネント。
        EntityRef tracking_target;
        EntityRef look_at_target;
    };
}
