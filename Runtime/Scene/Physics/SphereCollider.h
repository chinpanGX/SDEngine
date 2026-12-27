#pragma once

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 球の形（データだけ）。拡大は、3 軸の絶対値の最大を radius に掛ける。
    // is_trigger が真のあいだは、物理に入れない。material が空か引けないときは、摩擦 0.6、跳ね返り 0 で動く。
    struct SphereCollider
    {
        bool enabled = true;
        bool is_trigger = false;
        AssetRef material;
        Vector3 center;
        float radius = 0.5f;
    };
}
