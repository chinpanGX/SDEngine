#include "pch.h"

#include <algorithm>
#include <array>
#include <limits>
#include <span>
#include <tuple>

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
#include "Physics/ContactOrder.h"
#include "Physics/PhysicsWorldImpl.h"

namespace SDEngine::Physics
{
    namespace
    {
        constexpr JPH::uint MAX_CONTACT_POINTS = 4;
        // Jolt が面をまとめるときと同じ数。これを超えたら、足している途中でも減らす。
        constexpr JPH::uint MAX_MERGED_POINTS = 32;
        // これより近い 2 つの点は、同じ点とみなす。辺を共有する三角形は、同じ点を 1 つずつ出す。
        constexpr float SAME_POINT_DISTANCE_SQUARED = 1.0e-4f * 1.0e-4f;

        [[nodiscard]] bool IsSameShapePair(const ContactInfo& a, const ContactInfo& b)
        {
            return a.is_trigger == b.is_trigger && a.body_a.value == b.body_a.value &&
                   a.body_b.value == b.body_b.value && a.shape_a == b.shape_a && a.shape_b == b.shape_b;
        }

        using PointKey = std::tuple<float, float, float>;

        // a の面の上の点と b の面の上の点の中点を、位置の順に並べたもの。point_count 個だけが有効。
        // 点の並びは、Jolt の出す順なので使わない。中点にするのは、a と b が入れ替わっても変わらないため。
        [[nodiscard]] std::array<PointKey, 4> FindSortedMidpoints(const ContactInfo& contact)
        {
            std::array<PointKey, 4> midpoints{};
            for (uint32_t i = 0; i < contact.point_count; ++i)
            {
                const Vector3& on_a = contact.points_on_a[i];
                const Vector3& on_b = contact.points_on_b[i];
                midpoints[i] = {(on_a.x + on_b.x) * 0.5f, (on_a.y + on_b.y) * 0.5f, (on_a.z + on_b.z) * 0.5f};
            }
            std::sort(midpoints.begin(), midpoints.begin() + contact.point_count);
            return midpoints;
        }

        // 法線を、0 でない最初の成分が正になる向きにそろえたもの。a と b が入れ替わると、法線は逆を向くため。
        [[nodiscard]] PointKey GetUnsignedNormal(const Vector3& normal)
        {
            const float sign = PointKey{normal.x, normal.y, normal.z} < PointKey{} ? -1.0f : 1.0f;
            return {normal.x * sign, normal.y * sign, normal.z * sign};
        }

        // faces の点を、いちばん深い faces[0] に集める。点は、offset からの相対の位置にして減らす。
        // Jolt の減らし方が、a の重心からの距離を使うため。
        [[nodiscard]] ContactInfo MergeGroup(std::span<const ContactInfo> faces, JPH::RVec3Arg offset)
        {
            ContactInfo merged = faces[0];
            if (merged.has_sphere)
            {
                // 球が 1 つの平らな面に触れる点は 1 つ。Jolt は、隣の三角形の辺に近いだけの点も出すので、
                // いちばん深い点だけを残す。
                float deepest = -std::numeric_limits<float>::infinity();
                for (const ContactInfo& face : faces)
                {
                    for (uint32_t i = 0; i < face.point_count; ++i)
                    {
                        const Vector3& on_a = face.points_on_a[i];
                        const Vector3& on_b = face.points_on_b[i];
                        const float depth = Dot(Float3{on_b.x - on_a.x, on_b.y - on_a.y, on_b.z - on_a.z},
                                                Float3{merged.normal.x, merged.normal.y, merged.normal.z});
                        if (depth > deepest)
                        {
                            deepest = depth;
                            merged.points_on_a[0] = on_a;
                            merged.points_on_b[0] = on_b;
                            merged.point_count = 1;
                        }
                    }
                }
                return merged;
            }
            if (faces.size() == 1)
            {
                // 位置を変えないように、相対の位置にしないで、重なった点だけを除く。
                uint32_t count = 0;
                for (uint32_t i = 0; i < merged.point_count; ++i)
                {
                    const JPH::Vec3 on_a = ToJolt(merged.points_on_a[i]);
                    bool is_repeated = false;
                    for (uint32_t j = 0; j < count; ++j)
                    {
                        is_repeated = is_repeated ||
                                      (ToJolt(merged.points_on_a[j]) - on_a).LengthSq() <= SAME_POINT_DISTANCE_SQUARED;
                    }
                    if (!is_repeated)
                    {
                        merged.points_on_a[count] = merged.points_on_a[i];
                        merged.points_on_b[count] = merged.points_on_b[i];
                        ++count;
                    }
                }
                merged.point_count = count;
                return merged;
            }
            const JPH::Vec3 axis = -ToJolt(merged.normal);
            JPH::ContactPoints points_on_a;
            JPH::ContactPoints points_on_b;
            for (const ContactInfo& face : faces)
            {
                for (uint32_t i = 0; i < face.point_count; ++i)
                {
                    const JPH::Vec3 on_a = JPH::Vec3(JPH::RVec3(ToJolt(face.points_on_a[i])) - offset);
                    const bool is_repeated = std::ranges::any_of(points_on_a, [&on_a](JPH::Vec3Arg other) {
                        return (other - on_a).LengthSq() <= SAME_POINT_DISTANCE_SQUARED;
                    });
                    if (is_repeated)
                    {
                        continue;
                    }
                    points_on_a.push_back(on_a);
                    points_on_b.push_back(JPH::Vec3(JPH::RVec3(ToJolt(face.points_on_b[i])) - offset));
                    if (points_on_a.size() > MAX_MERGED_POINTS)
                    {
                        JPH::PruneContactPoints(axis, points_on_a, points_on_b JPH_IF_DEBUG_RENDERER(, offset));
                    }
                }
            }
            if (points_on_a.size() > MAX_CONTACT_POINTS)
            {
                JPH::PruneContactPoints(axis, points_on_a, points_on_b JPH_IF_DEBUG_RENDERER(, offset));
            }
            SetContactPoints(merged, offset, points_on_a, points_on_b);
            return merged;
        }
    }

    // 深さが同じなら、点の位置、次に法線で決める。床と壁の角に同じ深さで触れた形は、深さだけでは、
    // どちらの面が前かが Jolt の出す順で変わるため。
    // どの鍵も、a と b を入れ替えても変わらない。Jolt は、ID の小さい体を a にする。ID は作る順で決まるので、
    // a と b の向きに寄る鍵では、体を作る順で前後が変わる。
    [[nodiscard]] bool IsContactBefore(const ContactInfo& a, const ContactInfo& b)
    {
        if (a.penetration_depth != b.penetration_depth)
        {
            return a.penetration_depth > b.penetration_depth;
        }
        const std::array<PointKey, 4> midpoints_a = FindSortedMidpoints(a);
        const std::array<PointKey, 4> midpoints_b = FindSortedMidpoints(b);
        const std::span<const PointKey> span_a(midpoints_a.data(), a.point_count);
        const std::span<const PointKey> span_b(midpoints_b.data(), b.point_count);
        if (!std::ranges::equal(span_a, span_b))
        {
            return std::ranges::lexicographical_compare(span_a, span_b);
        }
        return GetUnsignedNormal(a.normal) < GetUnsignedNormal(b.normal);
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
        contact.has_sphere = IsSphere(body_a, manifold.mSubShapeID1) || IsSphere(body_b, manifold.mSubShapeID2);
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

    void ContactCollector::MergeFaces(const JPH::PhysicsSystem& system, float cos_max_delta)
    {
        // 同じ形の組を並べる。std::stable_sort は、ヒープを確保するので使わない。
        // 組の中も並べる。点を集める順で、重なった点のどれを残すかと、減らしたあとの点が変わるため。
        std::sort(this->contacts.begin(), this->contacts.end(), [](const ContactInfo& a, const ContactInfo& b) {
            const auto pair_a = std::tie(a.is_trigger, a.body_a.value, a.body_b.value, a.shape_a, a.shape_b);
            const auto pair_b = std::tie(b.is_trigger, b.body_a.value, b.body_b.value, b.shape_a, b.shape_b);
            return pair_a != pair_b ? pair_a < pair_b : IsContactBefore(a, b);
        });
        // まとめた接触は、読み終えた場所に前から詰める。
        auto out = this->contacts.begin();
        auto first = this->contacts.begin();
        while (first != this->contacts.end())
        {
            const auto pair_end = std::find_if(first + 1, this->contacts.end(), [first](const ContactInfo& contact) {
                return !IsSameShapePair(*first, contact);
            });
            if (first->is_trigger)
            {
                out = std::move(first, pair_end, out);
                first = pair_end;
                continue;
            }
            const JPH::Body* const body =
                system.GetBodyLockInterfaceNoLock().TryGetBody(JPH::BodyID(first->body_a.value));
            const JPH::RVec3 offset = body != nullptr ? body->GetCenterOfMassPosition() : JPH::RVec3::sZero();
            while (first != pair_end)
            {
                // いちばん深い接触（並べてあるので、先頭）の法線に近いものを、1 つの組にする。
                const Float3 normal{first->normal.x, first->normal.y, first->normal.z};
                const auto group_end =
                    std::partition(first + 1, pair_end, [&normal, cos_max_delta](const ContactInfo& contact) {
                        return Dot(Float3{contact.normal.x, contact.normal.y, contact.normal.z}, normal) >=
                               cos_max_delta;
                    });
                // std::partition は順を保たないので、並べ直す。
                std::sort(first + 1, group_end, IsContactBefore);
                std::sort(group_end, pair_end, IsContactBefore);
                *out = MergeGroup(std::span<const ContactInfo>(first, group_end), offset);
                ++out;
                first = group_end;
            }
        }
        this->contacts.erase(out, this->contacts.end());
    }

    std::span<const ContactInfo> ContactCollector::GetContacts() const
    {
        return this->contacts;
    }

    bool ContactCollector::HasDropped() const
    {
        return this->has_dropped;
    }

    bool IsSphere(const JPH::Body& body, const JPH::SubShapeID& id)
    {
        JPH::SubShapeID remainder;
        const JPH::Shape* const leaf = body.GetShape()->GetLeafShape(id, remainder);
        return leaf != nullptr && leaf->GetSubType() == JPH::EShapeSubType::Sphere;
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
                    contact.has_sphere =
                        IsSphere(*this->body, result.mSubShapeID1) || IsSphere(*other, result.mSubShapeID2);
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
