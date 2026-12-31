#pragma once

#include <cstdint>

#include "Core/Reflection/TrackedBool.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 値は Unity の CapsuleCollider の Direction と同じ。
    enum class CapsuleDirection : int32_t
    {
        XAxis = 0,
        YAxis = 1,
        ZAxis = 2,
    };

    // カプセルの形（データだけ）。height は、両端の半球を含む全体の長さ。
    // 拡大は、direction の軸の絶対値を height に、ほかの 2 軸の絶対値の大きいほうを radius に掛ける。
    // height が直径より短いとき（0 と負の値を含む）は、球になる。
    // is_trigger が真のあいだは、ほかの形を押さずに通す。物理の検索には当たる。material が空か引けないときは、摩擦
    // 0.6、跳ね返り 0 で動く。
    struct CapsuleCollider
    {
        // 変えると、物理の検索が世界と合わせ直す。
        static constexpr bool PHYSICS_TRACKED = true;

        TrackedBool enabled = true;
        bool is_trigger = false;
        AssetRef material;
        Vector3 center;
        float radius = 0.5f;
        float height = 1.0f;
        CapsuleDirection direction = CapsuleDirection::YAxis;
    };
}
