#pragma once

#include "Core/Reflection/TrackedBool.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 球の形（データだけ）。拡大は、3 軸の絶対値の最大を radius に掛ける。
    // is_trigger が真のあいだは、ほかの形を押さずに通す。物理の検索には当たる。material が空か引けないときは、摩擦
    // 0.6、跳ね返り 0 で動く。
    struct SphereCollider
    {
        // 変えると、物理の検索が世界と合わせ直す。
        static constexpr bool PHYSICS_TRACKED = true;

        TrackedBool enabled = true;
        bool is_trigger = false;
        AssetRef material;
        Vector3 center;
        float radius = 0.5f;
    };
}
