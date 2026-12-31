#pragma once

#include <vector>

#include "Core/Reflection/ValueTypes.h"
#include "Physics/ContactCollector.h"
#include "Physics/SurfaceMaterial.h"

// 読む .cpp が、先に Jolt の ContactListener.h と Body.h を読む。
namespace SDEngine::Physics
{
    // 接触面ごとに、2 つの形の値を混ぜて、摩擦と跳ね返りを決める。触れた組を contacts に足す。
    // Jolt が体をロックしたまま呼ぶので、ロックする関数を呼ばない。ヒープも確保しない。
    class SurfaceContactListener final : public JPH::ContactListener
    {
      public:
        // 体の番号（BodyID の index）、形の番号の順で引く。
        using SurfaceTable = std::vector<std::vector<SurfaceMaterial>>;

        // surfaces、shape_data、contacts は、このクラスより長く生きていること。
        SurfaceContactListener(const SurfaceTable& surfaces, const ShapeDataTable& shape_data,
                               ContactCollector& contacts);

        // 刻みの前に呼ぶ。Jolt がこの刻みで速度に足した重力の分を、滑る速さから引くために使う。
        void SetStep(const Vector3& step_gravity, float step_seconds);

        void OnContactAdded(const JPH::Body& body_a, const JPH::Body& body_b, const JPH::ContactManifold& manifold,
                            JPH::ContactSettings& settings) override;
        void OnContactPersisted(const JPH::Body& body_a, const JPH::Body& body_b, const JPH::ContactManifold& manifold,
                                JPH::ContactSettings& settings) override;

      private:
        void Apply(const JPH::Body& body_a, const JPH::Body& body_b, const JPH::ContactManifold& manifold,
                   JPH::ContactSettings& settings) const;

        const SurfaceTable& surfaces;
        const ShapeDataTable& shape_data;
        ContactCollector& contacts;
        Vector3 gravity;
        float delta_seconds = 0.0f;
    };
}
