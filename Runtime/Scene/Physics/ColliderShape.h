#pragma once

#include <cstdint>

#include <DirectXMath.h>

#include "Core/Result.h"
#include "Physics/PhysicsShape.h"
#include "Scene/Physics/BoxCollider.h"
#include "Scene/Physics/CapsuleCollider.h"
#include "Scene/Physics/MeshCollider.h"
#include "Scene/Physics/SphereCollider.h"

namespace SDEngine::Scene
{
    enum class ColliderProblem : uint8_t
    {
        // 値、行列、計算した形のどれかに、数でない値か無限大がある。
        NotFinite,
        // 拡大を掛けたあとの大きさ（Box の 3 辺、Sphere と Capsule の半径）が 0 以下。Mesh では、軸の拡大のどれかが 0。
        NotPositive,
        // Mesh Collider の形が無い。メッシュが空、形を引く入口が無い、形を引けない、のどれか。
        NoShape
    };

    // Collider の値から、拡大を掛けたあとの形を作る。
    // matrix は、Collider のローカルから、結果を置きたい座標への行列（行ベクトル）。物理は体から見た行列、
    // 線の表示はワールドの行列を渡す。
    // 行列の 3 本の軸の長さを拡大の絶対値として使い、ゆがみは無視する。layer は 0 のまま返すので、呼ぶ側が入れる。
    // 成功した形は、PhysicsWorld が InvalidShape で断る条件に当たらない。
    [[nodiscard]] Result<Physics::ShapeDesc, ColliderProblem> MakeShapeDesc(const BoxCollider& collider,
                                                                            const DirectX::XMFLOAT4X4& matrix);
    [[nodiscard]] Result<Physics::ShapeDesc, ColliderProblem> MakeShapeDesc(const SphereCollider& collider,
                                                                            const DirectX::XMFLOAT4X4& matrix);
    [[nodiscard]] Result<Physics::ShapeDesc, ColliderProblem> MakeShapeDesc(const CapsuleCollider& collider,
                                                                            const DirectX::XMFLOAT4X4& matrix);
    // Mesh Collider の形を引くときの拡大。鏡写しの行列は、Z の拡大を負にして表す。
    [[nodiscard]] Result<Vector3, ColliderProblem> FindMeshScale(const DirectX::XMFLOAT4X4& matrix);
    // 形は、GetPhysicsMeshProvider から引く。拡大は、引いた形に入っている。鏡写しの行列は、Z の拡大を負にして表す。
    // 使えない組（GetMeshColliderProblem）は見ない。呼ぶ側が先に確かめる。
    [[nodiscard]] Result<Physics::ShapeDesc, ColliderProblem> MakeShapeDesc(const MeshCollider& collider,
                                                                            const DirectX::XMFLOAT4X4& matrix);
}
