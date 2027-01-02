#pragma once

#include <memory>

#include "Core/Reflection/ValueTypes.h"
#include "Physics/MeshShape.h"

namespace SDEngine::Scene
{
    // Mesh Collider が、メッシュの参照から形を引く入口。Scene はアセットの読み込みに依存できないため、
    // 実体は呼び出し側（Runtime.exe の PhysicsMeshLibrary、テスト）が作ってここに置く。
    // 触るのは、システムを動かすスレッド（メインスレッド）だけ。
    class IPhysicsMeshProvider
    {
      public:
        virtual ~IPhysicsMeshProvider() = default;

        // scale は符号を含む。同じメッシュ、is_convex、scale には、同じ形を返すこと。刻みのたびに呼ばれる。
        // 引けないか、形を作れなければ nullptr。
        [[nodiscard]] virtual std::shared_ptr<const Physics::MeshShape> Find(const AssetRef& mesh, bool is_convex,
                                                                             const Vector3& scale) = 0;
        // 物理の刻みが 1 回済んだ。今のシーンが使う形は、もう引かれている。物理の部品が無いシーンの刻みでも呼ばれる。
        virtual void EndStep()
        {
        }
    };

    // nullptr なら、どの Mesh Collider も形を持たない。呼び出し側が所有し、外す前に nullptr を入れる。
    void SetPhysicsMeshProvider(IPhysicsMeshProvider* provider) noexcept;
    [[nodiscard]] IPhysicsMeshProvider* GetPhysicsMeshProvider() noexcept;
}
