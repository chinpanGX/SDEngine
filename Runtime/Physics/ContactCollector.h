#pragma once

#include <span>
#include <vector>

#include "Physics/PhysicsContact.h"

// 読む .cpp が、先に Jolt の ContactListener.h と Body.h を読む。
namespace SDEngine::Physics
{
    // 1 つの刻みで触れていた形の組を集める。前の刻みは知らない。
    class ContactCollector
    {
      public:
        // capacity 件までは、ヒープを確保せずに足せる。
        explicit ContactCollector(uint32_t capacity);

        void Clear();
        // 接触のリスナから呼ぶ。Jolt が体をロックしたまま呼ぶので、ヒープを確保しない。
        // 置き場が足りなければ、その組を捨てる。
        void AddManifold(const JPH::Body& body_a, const JPH::Body& body_b, const JPH::ContactManifold& manifold);
        // 置き場が足りなければ、伸ばす。
        void Add(const ContactInfo& contact);
        [[nodiscard]] std::span<const ContactInfo> GetContacts() const;

      private:
        std::vector<ContactInfo> contacts;
    };

    // offset からの相対の位置を、ワールドの位置にして入れる。4 つを超えた分は捨てる。
    void SetContactPoints(ContactInfo& contact, JPH::RVec3Arg offset, const JPH::ContactPoints& points_on_a,
                          const JPH::ContactPoints& points_on_b);
}
