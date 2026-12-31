#pragma once

#include <span>
#include <vector>

#include "Physics/PhysicsContact.h"
#include "Physics/ShapeData.h"

namespace JPH
{
    class PhysicsSystem;
}

// 読む .cpp が、先に Jolt の ContactListener.h と Body.h を読む。
namespace SDEngine::Physics
{
    // 1 つの刻みで触れていた形の組を集める。前の刻みは知らない。
    class ContactCollector
    {
      public:
        // listener_capacity は、1 つの刻みで AddManifold が足せる数。
        // shape_data は、このクラスより長く生きていること。
        ContactCollector(uint32_t listener_capacity, const ShapeDataTable& shape_data);

        void Clear();
        // 今ある組のあとに、listener_capacity 件の空きを作る。AddManifold は、この空きにだけ足せる。
        // 前の刻みより組が増えたときだけ、ヒープを確保する。
        void ReserveForListener();
        // 接触のリスナから呼ぶ。Jolt が体をロックしたまま呼ぶので、ヒープを確保しない。
        // 置き場が足りなければ、その組を捨てて、HasDropped が真になる。
        void AddManifold(const JPH::Body& body_a, const JPH::Body& body_b, const JPH::ContactManifold& manifold);
        // 置き場が足りなければ、伸ばす。
        void Add(const ContactInfo& contact);
        // 同じ形の組の接触を、法線の近いものごとに 1 つにまとめる。点は 4 つまでに減らす。刻みの終わりに呼ぶ。
        // Jolt は、形が 2 つ以上ある体と、調べた組では、三角形 1 枚ごとに接触を出す。そのままだと、平らな床でも
        // 三角形の数だけ点が重なる。cos_max_delta は、まとめる法線の差の cos。並びの順は変わる。
        void MergeFaces(const JPH::PhysicsSystem& system, float cos_max_delta);
        [[nodiscard]] std::span<const ContactInfo> GetContacts() const;
        // 最後の Clear のあとに、AddManifold が組を捨てたか。
        [[nodiscard]] bool HasDropped() const;

      private:
        const ShapeDataTable& shape_data;
        std::vector<ContactInfo> contacts;
        uint32_t listener_capacity = 0;
        bool has_dropped = false;
    };

    // 体の中の、id が指す形が球か。
    [[nodiscard]] bool IsSphere(const JPH::Body& body, const JPH::SubShapeID& id);

    // offset からの相対の位置を、ワールドの位置にして入れる。4 つを超えた分は捨てる。
    void SetContactPoints(ContactInfo& contact, JPH::RVec3Arg offset, const JPH::ContactPoints& points_on_a,
                          const JPH::ContactPoints& points_on_b);
}
