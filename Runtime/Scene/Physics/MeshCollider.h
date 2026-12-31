#pragma once

#include <cstdint>

#include "Core/Reflection/TrackedBool.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    struct Rigidbody;

    // メッシュの形（データだけ）。convex が偽なら、メッシュの三角形をそのまま使う。真なら、頂点を包む凸の形を使う。
    // 拡大は、符号を含めて 3 軸とも掛ける。mesh が空のあいだは、形が無い。MeshFilter のメッシュでは代えない。
    // convex が偽の形は、Rigidbody の無い体と Is Kinematic がオンの体だけに使える。Trigger にもできない。
    // is_trigger が真のあいだは、ほかの形を押さずに通す。物理の検索には当たる。material が空か引けないときは、摩擦
    // 0.6、跳ね返り 0 で動く。
    struct MeshCollider
    {
        // 変えると、物理の検索が世界と合わせ直す。
        static constexpr bool PHYSICS_TRACKED = true;

        TrackedBool enabled = true;
        bool convex = false;
        bool is_trigger = false;
        AssetRef material;
        AssetRef mesh;
    };

    // Mesh Collider を使えない組。
    enum class MeshColliderProblem : uint8_t
    {
        None,
        // convex が偽の Trigger。
        TriangleTrigger,
        // convex が偽で、持ち主の Rigidbody の Is Kinematic がオフ。位置と回転を全部固定した Rigidbody も含む。
        TriangleOnDynamic
    };

    // owner は、体の持ち主の使える Rigidbody。無ければ nullptr。
    [[nodiscard]] MeshColliderProblem GetMeshColliderProblem(const MeshCollider& collider, const Rigidbody* owner);
}
