#pragma once

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 箱の形（データだけ）。center と size は、エンティティのローカルの値。拡大は、軸ごとの絶対値を掛ける。
    // is_trigger が真のあいだは、物理に入れない。material が空か引けないときは、摩擦 0.6、跳ね返り 0 で動く。
    struct BoxCollider
    {
        bool enabled = true;
        bool is_trigger = false;
        AssetRef material;
        Vector3 center;
        Vector3 size{1.0f, 1.0f, 1.0f};
    };
}
