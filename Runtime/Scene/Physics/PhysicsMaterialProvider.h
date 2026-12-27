#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"
#include "Physics/SurfaceMaterial.h"

namespace SDEngine::Scene
{
    // PhysicsScene が、Collider の Material の参照から値を引く入口。Scene はアセットの読み込みに依存できないため、
    // 実体は呼び出し側（Runtime.exe の PhysicsMaterialLibrary、テスト）が作ってここに置く。
    // 触るのは、システムを動かすスレッド（メインスレッド）だけ。
    class IPhysicsMaterialProvider
    {
      public:
        virtual ~IPhysicsMaterialProvider() = default;

        // 空の参照と、引けない参照は、既定の値を返す。返す値は、PhysicsWorld が受ける範囲に収まっていること。
        [[nodiscard]] virtual Physics::SurfaceMaterial Find(const AssetRef& material) = 0;
        // 同じ参照に返す値が 1 つでも変わったら増える。1 から始まる。初めて引いた参照を読んだだけでは増えない。
        [[nodiscard]] virtual uint64_t GetRevision() const noexcept = 0;
    };

    // nullptr なら、どの Collider も既定の値で動く。呼び出し側が所有し、外す前に nullptr を入れる。
    void SetPhysicsMaterialProvider(IPhysicsMaterialProvider* provider) noexcept;
    [[nodiscard]] IPhysicsMaterialProvider* GetPhysicsMaterialProvider() noexcept;
}
