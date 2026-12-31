#include "pch.h"

#include "Physics/PhysicsQuery.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "Core/Assert.h"

#pragma warning(push, 0)
#include <Jolt/Jolt.h>

#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Geometry/AABox.h>
#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyLockInterface.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollector.h>
#include <Jolt/Physics/Collision/NarrowPhaseQuery.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/ShapeFilter.h>
#include <Jolt/Physics/Collision/SimShapeFilter.h>
#include <Jolt/Physics/EPhysicsUpdateError.h>
#include <Jolt/Physics/PhysicsSystem.h>
#pragma warning(pop)

#include "Physics/PhysicsWorldImpl.h"
#include "Physics/QueryLeafFilter.h"

namespace SDEngine::Physics
{
    namespace
    {
        // 向きの長さの 2 乗と 1 の差の上限。
        constexpr float UNIT_TOLERANCE = 1e-3f;
        // これ以下の half_height は球にする。Jolt のカプセルは 0 を受けないため。
        constexpr float MIN_CAPSULE_HALF_HEIGHT = 1e-5f;

        [[nodiscard]] bool IsUnit(const Vector3& direction)
        {
            const float length_squared =
                direction.x * direction.x + direction.y * direction.y + direction.z * direction.z;
            return std::abs(length_squared - 1.0f) <= UNIT_TOLERANCE;
        }

        [[nodiscard]] bool IsValidLength(float value)
        {
            return std::isfinite(value) && value > 0.0f;
        }

        void CheckShape(const ShapeDesc& shape)
        {
            Check(IsFinite(shape.position) && IsFinite(shape.rotation), "the pose of a query shape must be finite");
            switch (shape.type)
            {
            case ShapeType::Box:
                Check(IsValidLength(shape.half_extents.x) && IsValidLength(shape.half_extents.y) &&
                          IsValidLength(shape.half_extents.z),
                      "the half extents of a query box must be positive");
                break;
            case ShapeType::Sphere:
                Check(IsValidLength(shape.radius), "the radius of a query sphere must be positive");
                break;
            case ShapeType::Capsule:
                Check(IsValidLength(shape.radius) && std::isfinite(shape.half_height) && shape.half_height >= 0.0f,
                      "the size of a query capsule must be positive");
                break;
            case ShapeType::Mesh:
                // 三角形の形どうしの当たりを、Jolt は持たない。
                Check(false, "a mesh can not be a query shape");
                break;
            }
        }

        // 形を囲む球の半径。
        [[nodiscard]] double GetBoundingRadius(const ShapeDesc& shape)
        {
            switch (shape.type)
            {
            case ShapeType::Box:
                return std::sqrt(static_cast<double>(shape.half_extents.x) * shape.half_extents.x +
                                 static_cast<double>(shape.half_extents.y) * shape.half_extents.y +
                                 static_cast<double>(shape.half_extents.z) * shape.half_extents.z);
            case ShapeType::Sphere:
                return shape.radius;
            case ShapeType::Capsule:
                return static_cast<double>(shape.radius) + shape.half_height;
            case ShapeType::Mesh:
                break;
            }
            return 0.0;
        }

        // 世界の外接の箱より先へは調べない。Jolt は無限大の距離を受けず、とても大きい有限の値では長さの 2 乗が
        // あふれるため。体が無いときと、調べる長さが残らないときは、負の値を返す。
        [[nodiscard]] float LimitDistance(const JPH::PhysicsSystem& system, const Vector3& origin, float max_distance,
                                          double bounding_radius)
        {
            if (system.GetNumBodies() == 0)
            {
                return -1.0f;
            }
            const JPH::AABox bounds = system.GetBounds();
            if (!bounds.IsValid())
            {
                return -1.0f;
            }
            const float origin_values[3] = {origin.x, origin.y, origin.z};
            double sum = 0.0;
            for (uint32_t axis = 0; axis < 3; ++axis)
            {
                const double to_min = std::abs(static_cast<double>(origin_values[axis]) - bounds.mMin[axis]);
                const double to_max = std::abs(static_cast<double>(origin_values[axis]) - bounds.mMax[axis]);
                const double farthest = std::max(to_min, to_max);
                sum += farthest * farthest;
            }
            const double limit = std::sqrt(sum) + bounding_radius;
            if (!(limit > 0.0))
            {
                return -1.0f;
            }
            return limit < static_cast<double>(max_distance) ? static_cast<float>(limit) : max_distance;
        }

        // 途中で打ち切らずに、全部を集める。Jolt が返す順は決まっていないので、近いものを選ぶのは呼ぶ側が並べてから。
        class RayCollector final : public JPH::CastRayCollector
        {
          public:
            RayCollector(const JPH::PhysicsSystem& system, const ShapeDataTable& shape_data, const JPH::RRayCast& ray,
                         float length, std::vector<QueryHit>& hits)
                : system(system), shape_data(shape_data), ray(ray), length(length), hits(hits)
            {
            }

            void AddHit(const JPH::RayCastResult& result) override
            {
                // 面の上から始めた線は、当たったとみなさない。
                if (result.mFraction <= 0.0f)
                {
                    return;
                }
                const JPH::Body* const body = this->system.GetBodyLockInterfaceNoLock().TryGetBody(result.mBodyID);
                if (body == nullptr)
                {
                    return;
                }
                const JPH::RVec3 point = this->ray.GetPointOnRay(result.mFraction);
                const JPH::Vec3 normal = body->GetWorldSpaceSurfaceNormal(result.mSubShapeID2, point);
                this->hits.push_back(QueryHit{BodyId{result.mBodyID.GetIndexAndSequenceNumber()},
                                              GetShapeIndex(this->shape_data, *body, result.mSubShapeID2),
                                              FromJolt(JPH::Vec3(point)), FromJolt(normal),
                                              result.mFraction * this->length});
            }

          private:
            const JPH::PhysicsSystem& system;
            const ShapeDataTable& shape_data;
            const JPH::RRayCast& ray;
            float length;
            std::vector<QueryHit>& hits;
        };

        class ShapeCastCollector final : public JPH::CastShapeCollector
        {
          public:
            ShapeCastCollector(const JPH::PhysicsSystem& system, const ShapeDataTable& shape_data,
                               JPH::Vec3Arg direction, float length, std::vector<QueryHit>& hits)
                : system(system), shape_data(shape_data), fallback_normal(-direction), length(length), hits(hits)
            {
            }

            void AddHit(const JPH::ShapeCastResult& result) override
            {
                // 始めから重なる形は、当たったとみなさない。
                if (result.mFraction <= 0.0f)
                {
                    return;
                }
                const JPH::Body* const body = this->system.GetBodyLockInterfaceNoLock().TryGetBody(result.mBodyID2);
                if (body == nullptr)
                {
                    return;
                }
                // mPenetrationAxis は、調べる形から相手へ向く。
                const JPH::Vec3 normal = (-result.mPenetrationAxis).NormalizedOr(this->fallback_normal);
                this->hits.push_back(QueryHit{BodyId{result.mBodyID2.GetIndexAndSequenceNumber()},
                                              GetShapeIndex(this->shape_data, *body, result.mSubShapeID2),
                                              FromJolt(result.mContactPointOn2), FromJolt(normal),
                                              result.mFraction * this->length});
            }

          private:
            const JPH::PhysicsSystem& system;
            const ShapeDataTable& shape_data;
            JPH::Vec3 fallback_normal;
            float length;
            std::vector<QueryHit>& hits;
        };

        // 動かす体の形と、相手の形の組を、刻みの当たりと同じ決まり（レイヤーと Trigger）で見る。
        class BodyCastFilter final : public JPH::ShapeFilter
        {
          public:
            BodyCastFilter(const JPH::PhysicsSystem& system, const JPH::SimShapeFilter& pair_filter,
                           const JPH::Body& moved)
                : system(system), pair_filter(pair_filter), moved(moved)
            {
            }

            bool ShouldCollide(const JPH::Shape*, const JPH::SubShapeID&) const override
            {
                return true;
            }

            bool ShouldCollide(const JPH::Shape* moved_shape, const JPH::SubShapeID& moved_sub_shape,
                               const JPH::Shape* shape, const JPH::SubShapeID& sub_shape) const override
            {
                const JPH::Body* const body = this->system.GetBodyLockInterfaceNoLock().TryGetBody(this->mBodyID2);
                return body != nullptr && this->pair_filter.ShouldCollide(this->moved, moved_shape, moved_sub_shape,
                                                                          *body, shape, sub_shape);
            }

          private:
            const JPH::PhysicsSystem& system;
            const JPH::SimShapeFilter& pair_filter;
            const JPH::Body& moved;
        };

        // Dynamic でない体の、動きに逆らう面のうち、いちばん手前の割合を覚える。
        class BlockingCastCollector final : public JPH::CastShapeCollector
        {
          public:
            BlockingCastCollector(const JPH::PhysicsSystem& system, JPH::Vec3Arg direction)
                : system(system), direction(FromJolt(direction))
            {
            }

            void AddHit(const JPH::ShapeCastResult& result) override
            {
                const JPH::Body* const body = this->system.GetBodyLockInterfaceNoLock().TryGetBody(result.mBodyID2);
                // mPenetrationAxis は、動かす形から相手へ向く。沿う面と、離れる面は止めない。床に置いた体を、
                // 床に沿って動かせるようにするため。
                if (body == nullptr || body->IsDynamic() ||
                    ToJolt(this->direction).Dot(result.mPenetrationAxis.NormalizedOr(JPH::Vec3::sZero())) <
                        MIN_BLOCKING_DOT)
                {
                    return;
                }
                this->fraction = std::min(this->fraction, result.mFraction);
            }

            [[nodiscard]] float GetFraction() const
            {
                return this->fraction;
            }

          private:
            // 動きの向きと、相手へ向く軸の内積が、これ以上の面を「逆らう」とする。
            static constexpr float MIN_BLOCKING_DOT = 0.01f;

            const JPH::PhysicsSystem& system;
            // Jolt の Vec3 で持つと、16 バイトの境界のために型が詰め物を持つ。
            Vector3 direction;
            float fraction = 1.0f;
        };

        class OverlapCollector final : public JPH::CollideShapeCollector
        {
          public:
            OverlapCollector(const JPH::PhysicsSystem& system, const ShapeDataTable& shape_data,
                             std::vector<OverlapHit>& hits)
                : system(system), shape_data(shape_data), hits(hits)
            {
            }

            void AddHit(const JPH::CollideShapeResult& result) override
            {
                const JPH::Body* const body = this->system.GetBodyLockInterfaceNoLock().TryGetBody(result.mBodyID2);
                if (body == nullptr)
                {
                    return;
                }
                this->hits.push_back(OverlapHit{BodyId{result.mBodyID2.GetIndexAndSequenceNumber()},
                                                GetShapeIndex(this->shape_data, *body, result.mSubShapeID2)});
            }

          private:
            const JPH::PhysicsSystem& system;
            const ShapeDataTable& shape_data;
            std::vector<OverlapHit>& hits;
        };

        // 調べる形をスタックに作って function に渡す。検索のたびにヒープを確保しないため。
        template <typename Function> void WithQueryShape(const ShapeDesc& desc, Function&& function)
        {
            if (desc.type == ShapeType::Box)
            {
                // 丸みを付けると、角で当たる距離がずれる。
                JPH::BoxShape box(ToJolt(desc.half_extents), 0.0f);
                // スタックに置いた形を、参照の数が 0 になったときに delete させない。
                box.SetEmbedded();
                function(box);
            }
            else if (desc.type == ShapeType::Sphere || desc.half_height <= MIN_CAPSULE_HALF_HEIGHT)
            {
                JPH::SphereShape sphere(desc.radius);
                sphere.SetEmbedded();
                function(sphere);
            }
            else
            {
                JPH::CapsuleShape capsule(desc.half_height, desc.radius);
                capsule.SetEmbedded();
                function(capsule);
            }
        }

        [[nodiscard]] JPH::RMat44 GetQueryTransform(const ShapeDesc& shape)
        {
            return JPH::RMat44::sRotationTranslation(ToNormalizedJolt(shape.rotation), ToJolt(shape.position));
        }
    }

    void PhysicsWorld::CastRay(const Vector3& origin, const Vector3& direction, float max_distance,
                               const QueryFilter& filter, std::vector<QueryHit>& hits) const
    {
        Check(IsFinite(origin), "the origin of a ray must be finite");
        Check(IsFinite(direction) && IsUnit(direction), "the direction of a ray must have the length 1");
        Check(max_distance > 0.0f, "the distance of a ray must be greater than 0");
        const JPH::PhysicsSystem& system = *this->impl->physics_system;
        const float length = LimitDistance(system, origin, max_distance, 0.0);
        if (length <= 0.0f)
        {
            return;
        }
        const JPH::RRayCast ray(ToJolt(origin), ToJolt(direction) * length);
        JPH::RayCastSettings settings;
        // 中から始めた線を、当てない。裏の面は、既定で無視する。
        settings.mTreatConvexAsSolid = false;
        const LeafFilter shape_filter(system, this->impl->shape_data, filter);
        RayCollector collector(system, this->impl->shape_data, ray, length, hits);
        system.GetNarrowPhaseQueryNoLock().CastRay(ray, settings, collector, JPH::BroadPhaseLayerFilter(),
                                                   JPH::ObjectLayerFilter(), JPH::BodyFilter(), shape_filter);
    }

    void PhysicsWorld::CastShape(const ShapeDesc& shape, const Vector3& direction, float max_distance,
                                 const QueryFilter& filter, std::vector<QueryHit>& hits) const
    {
        CheckShape(shape);
        Check(IsFinite(direction) && IsUnit(direction), "the direction of a shape cast must have the length 1");
        Check(max_distance > 0.0f, "the distance of a shape cast must be greater than 0");
        const JPH::PhysicsSystem& system = *this->impl->physics_system;
        const float length = LimitDistance(system, shape.position, max_distance, GetBoundingRadius(shape));
        if (length <= 0.0f)
        {
            return;
        }
        const JPH::Vec3 jolt_direction = ToJolt(direction);
        const LeafFilter shape_filter(system, this->impl->shape_data, filter);
        ShapeCastCollector collector(system, this->impl->shape_data, jolt_direction, length, hits);
        WithQueryShape(shape, [&](const JPH::Shape& query_shape) {
            const JPH::RShapeCast cast = JPH::RShapeCast::sFromWorldTransform(
                &query_shape, JPH::Vec3::sReplicate(1.0f), GetQueryTransform(shape), jolt_direction * length);
            const JPH::ShapeCastSettings settings;
            system.GetNarrowPhaseQueryNoLock().CastShape(cast, settings, JPH::RVec3::sZero(), collector,
                                                         JPH::BroadPhaseLayerFilter(), JPH::ObjectLayerFilter(),
                                                         JPH::BodyFilter(), shape_filter);
        });
    }

    float PhysicsWorld::GetFreeDistance(BodyId body, const Vector3& direction, float max_distance) const
    {
        Check(IsFinite(direction) && IsUnit(direction), "the direction of a body cast must have the length 1");
        Check(max_distance > 0.0f, "the distance of a body cast must be greater than 0");
        const JPH::BodyID id = this->impl->Resolve(body);
        const JPH::Body& jolt_body = this->impl->GetBody(id);
        const JPH::PhysicsSystem& system = *this->impl->physics_system;
        const JPH::Vec3 jolt_direction = ToJolt(direction);
        const JPH::RShapeCast cast =
            JPH::RShapeCast::sFromWorldTransform(jolt_body.GetShape(), JPH::Vec3::sReplicate(1.0f),
                                                 jolt_body.GetCenterOfMassTransform(), jolt_direction * max_distance);
        JPH::ShapeCastSettings settings;
        // 始めから重なる相手の向きを、正しく取る。
        settings.mReturnDeepestPoint = true;
        const BodyCastFilter shape_filter(system, this->impl->shape_pair_filter, jolt_body);
        BlockingCastCollector collector(system, jolt_direction);
        system.GetNarrowPhaseQueryNoLock().CastShape(cast, settings, JPH::RVec3::sZero(), collector,
                                                     JPH::BroadPhaseLayerFilter(), JPH::ObjectLayerFilter(),
                                                     JPH::IgnoreSingleBodyFilter(id), shape_filter);
        return collector.GetFraction() * max_distance;
    }

    void PhysicsWorld::OverlapShape(const ShapeDesc& shape, const QueryFilter& filter,
                                    std::vector<OverlapHit>& hits) const
    {
        CheckShape(shape);
        const JPH::PhysicsSystem& system = *this->impl->physics_system;
        const LeafFilter shape_filter(system, this->impl->shape_data, filter);
        OverlapCollector collector(system, this->impl->shape_data, hits);
        WithQueryShape(shape, [&](const JPH::Shape& query_shape) {
            const JPH::CollideShapeSettings settings;
            system.GetNarrowPhaseQueryNoLock().CollideShape(
                &query_shape, JPH::Vec3::sReplicate(1.0f), GetQueryTransform(shape), settings, JPH::RVec3::sZero(),
                collector, JPH::BroadPhaseLayerFilter(), JPH::ObjectLayerFilter(), JPH::BodyFilter(), shape_filter);
        });
    }
}
