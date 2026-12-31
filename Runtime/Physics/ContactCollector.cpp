#include "pch.h"

#include <algorithm>

#pragma warning(push, 0)
#include <Jolt/Jolt.h>

#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyLockInterface.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/ManifoldBetweenTwoFaces.h>
#include <Jolt/Physics/Collision/NarrowPhaseQuery.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>
#include <Jolt/Physics/Collision/ShapeFilter.h>
#include <Jolt/Physics/Collision/SimShapeFilter.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#pragma warning(pop)

#include "Physics/ContactCollector.h"
#include "Physics/PhysicsWorldImpl.h"

namespace SDEngine::Physics
{
    namespace
    {
        constexpr JPH::uint MAX_CONTACT_POINTS = 4;
    }

    ContactCollector::ContactCollector(uint32_t listener_capacity, const ShapeDataTable& shape_data)
        : shape_data(shape_data), listener_capacity(listener_capacity)
    {
        this->contacts.reserve(listener_capacity);
    }

    void ContactCollector::Clear()
    {
        this->contacts.clear();
        this->has_dropped = false;
    }

    void ContactCollector::ReserveForListener()
    {
        this->contacts.reserve(this->contacts.size() + this->listener_capacity);
    }

    void ContactCollector::AddManifold(const JPH::Body& body_a, const JPH::Body& body_b,
                                       const JPH::ContactManifold& manifold)
    {
        if (this->contacts.size() == this->contacts.capacity())
        {
            this->has_dropped = true;
            return;
        }
        ContactInfo contact;
        contact.body_a = BodyId{body_a.GetID().GetIndexAndSequenceNumber()};
        contact.body_b = BodyId{body_b.GetID().GetIndexAndSequenceNumber()};
        // 上の 32 ビットが、体の中の形の番号。
        contact.shape_a = static_cast<uint32_t>(
            FindShapeData(this->shape_data, body_a, body_a.GetShape()->GetSubShapeUserData(manifold.mSubShapeID1),
                          manifold.mSubShapeID1) >>
            32);
        contact.shape_b = static_cast<uint32_t>(
            FindShapeData(this->shape_data, body_b, body_b.GetShape()->GetSubShapeUserData(manifold.mSubShapeID2),
                          manifold.mSubShapeID2) >>
            32);
        // Jolt の法線は、a から b への向き。
        contact.normal = FromJolt(-manifold.mWorldSpaceNormal);
        contact.penetration_depth = manifold.mPenetrationDepth;
        SetContactPoints(contact, manifold.mBaseOffset, manifold.mRelativeContactPointsOn1,
                         manifold.mRelativeContactPointsOn2);
        this->contacts.push_back(contact);
    }

    void ContactCollector::Add(const ContactInfo& contact)
    {
        this->contacts.push_back(contact);
    }

    std::span<const ContactInfo> ContactCollector::GetContacts() const
    {
        return this->contacts;
    }

    bool ContactCollector::HasDropped() const
    {
        return this->has_dropped;
    }

    void SetContactPoints(ContactInfo& contact, JPH::RVec3Arg offset, const JPH::ContactPoints& points_on_a,
                          const JPH::ContactPoints& points_on_b)
    {
        contact.point_count = std::min(points_on_a.size(), MAX_CONTACT_POINTS);
        for (JPH::uint i = 0; i < contact.point_count; ++i)
        {
            contact.points_on_a[i] = FromJolt(JPH::Vec3(offset + points_on_a[i]));
            contact.points_on_b[i] = FromJolt(JPH::Vec3(offset + points_on_b[i]));
        }
    }

    void PhysicsWorld::Impl::CollectQueriedContacts()
    {
        // Jolt は、動く体（Jolt の Dynamic）の無い組と、Trigger の組の接触を作らない。その組を、ここで調べる。
        class Collector final : public JPH::CollideShapeCollector
        {
          public:
            explicit Collector(Impl& impl) : impl(impl)
            {
            }

            void Begin(const JPH::Body& query_body, bool is_query_frozen)
            {
                this->body = &query_body;
                this->is_frozen = is_query_frozen;
            }

            void AddHit(const JPH::CollideShapeResult& result) override
            {
                const JPH::PhysicsSystem& system = *this->impl.physics_system;
                const JPH::Body* const other = system.GetBodyLockInterfaceNoLock().TryGetBody(result.mBodyID2);
                if (other == nullptr)
                {
                    return;
                }
                const JPH::uint64 data_a = FindShapeData(
                    this->impl.shape_data, *this->body,
                    this->body->GetShape()->GetSubShapeUserData(result.mSubShapeID1), result.mSubShapeID1);
                const JPH::uint64 data_b =
                    FindShapeData(this->impl.shape_data, *other,
                                  other->GetShape()->GetSubShapeUserData(result.mSubShapeID2), result.mSubShapeID2);
                const uint32_t low_a = static_cast<uint32_t>(data_a);
                const uint32_t low_b = static_cast<uint32_t>(data_b);
                if (low_a == 0 || low_b == 0 ||
                    !LayersCollide(this->impl.matrix, (low_a & SHAPE_LAYER_MASK) - 1, (low_b & SHAPE_LAYER_MASK) - 1))
                {
                    return;
                }
                const BodyRecord& record = this->impl.records[this->body->GetID().GetIndex()];
                const BodyRecord& other_record = this->impl.records[result.mBodyID2.GetIndex()];
                ContactInfo contact;
                contact.body_a = BodyId{record.id};
                contact.body_b = BodyId{other_record.id};
                contact.shape_a = static_cast<uint32_t>(data_a >> 32);
                contact.shape_b = static_cast<uint32_t>(data_b >> 32);
                contact.penetration_depth = result.mPenetrationDepth;
                if (((low_a | low_b) & SHAPE_TRIGGER_FLAG) != 0)
                {
                    // 6 つを固定した体は、Collision のために離れた形も調べている。Trigger は、重なった形だけ。
                    // 動かない体どうしの Trigger は、知らせない。
                    if (result.mPenetrationDepth < 0.0f ||
                        (record.desc.motion == BodyMotion::Static && other_record.desc.motion == BodyMotion::Static))
                    {
                        return;
                    }
                    contact.is_trigger = true;
                }
                else
                {
                    // 動く体のある組は、接触のリスナに来る。残りで Collision になるのは、6 つを固定した体の組だけ。
                    if (!this->is_frozen || other->IsDynamic())
                    {
                        return;
                    }
                    // 点の作り方は、Jolt が動く体の組で使うものと同じにする。違うと、点の数が変わる。
                    const JPH::PhysicsSettings& settings = system.GetPhysicsSettings();
                    const JPH::RVec3 offset = this->body->GetCenterOfMassPosition();
                    const JPH::Vec3 normal = result.mPenetrationAxis.Normalized();
                    JPH::ContactPoints points_on_a;
                    JPH::ContactPoints points_on_b;
                    JPH::ManifoldBetweenTwoFaces(
                        result.mContactPointOn1, result.mContactPointOn2, result.mPenetrationAxis,
                        settings.mSpeculativeContactDistance + settings.mManifoldTolerance, result.mShape1Face,
                        result.mShape2Face, points_on_a, points_on_b JPH_IF_DEBUG_RENDERER(, offset));
                    if (points_on_a.size() > MAX_CONTACT_POINTS)
                    {
                        JPH::PruneContactPoints(normal, points_on_a, points_on_b JPH_IF_DEBUG_RENDERER(, offset));
                    }
                    // Jolt の向きは、a を b から押し出す向きの逆。
                    contact.normal = FromJolt(-normal);
                    SetContactPoints(contact, offset, points_on_a, points_on_b);
                }
                this->impl.contact_collector.Add(contact);
            }

          private:
            Impl& impl;
            const JPH::Body* body = nullptr;
            bool is_frozen = false;
        };

        // Jolt は、三角形の形どうしの当たりを持たない。呼ぶと止まるので、その組を先に外す。
        // この組が出す知らせは無い。三角形の形は Trigger にならず、Dynamic の体にも付かない。
        class MeshPairFilter final : public JPH::ShapeFilter
        {
          public:
            bool ShouldCollide(const JPH::Shape* shape_a, const JPH::SubShapeID&, const JPH::Shape* shape_b,
                               const JPH::SubShapeID&) const override
            {
                return shape_a->GetSubType() != JPH::EShapeSubType::Mesh ||
                       shape_b->GetSubType() != JPH::EShapeSubType::Mesh;
            }
        };

        Collector collector(*this);
        const MeshPairFilter mesh_pair_filter;
        const JPH::NarrowPhaseQuery& query = this->physics_system->GetNarrowPhaseQueryNoLock();
        const float contact_distance = this->physics_system->GetPhysicsSettings().mSpeculativeContactDistance;
        // 記録は、体の番号で引く並び。調べる体の一覧は持たずに、空きも含めて全部を見る。
        for (const BodyRecord& record : this->records)
        {
            if (record.id == 0xffffffffu)
            {
                continue;
            }
            const JPH::BodyID id(record.id);
            const JPH::Body& jolt_body = this->GetBody(id);
            const bool is_frozen = record.desc.motion == BodyMotion::Dynamic && jolt_body.IsStatic();
            if ((!is_frozen && !record.has_trigger) || this->surfaces[id.GetIndex()].empty())
            {
                continue;
            }
            JPH::CollideShapeSettings settings;
            if (is_frozen)
            {
                // 面を集めないと、接触点が 1 つになる。離れた形も、動く体の組と同じ距離まで接触にする。
                settings.mCollectFacesMode = JPH::ECollectFacesMode::CollectFaces;
                settings.mMaxSeparationDistance = contact_distance;
            }
            collector.Begin(jolt_body, is_frozen);
            query.CollideShape(jolt_body.GetShape(), JPH::Vec3::sReplicate(1.0f), jolt_body.GetCenterOfMassTransform(),
                               settings, jolt_body.GetCenterOfMassPosition(), collector, JPH::BroadPhaseLayerFilter(),
                               JPH::ObjectLayerFilter(), JPH::IgnoreSingleBodyFilter(id), mesh_pair_filter);
        }
    }
}
