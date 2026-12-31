#include "pch.h"

#include <algorithm>

#pragma warning(push, 0)
#include <Jolt/Jolt.h>

#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>
#pragma warning(pop)

#include "Physics/SurfaceContactListener.h"

namespace SDEngine::Physics
{
    namespace
    {
        // これより遅く滑る接触は、止まっているとみなす。メートル毎秒。
        constexpr float STATIC_FRICTION_SPEED = 0.01f;
        constexpr SurfaceMaterial DEFAULT_SURFACE;

        struct Velocity
        {
            JPH::Vec3 linear;
            JPH::Vec3 angular;
        };

        [[nodiscard]] const SurfaceMaterial& FindSurface(const SurfaceContactListener::SurfaceTable& surfaces,
                                                         const ShapeDataTable& shape_data, const JPH::Body& body,
                                                         const JPH::SubShapeID& sub_shape)
        {
            // 上の 32 ビットが、体の中の形の番号。
            const size_t shape_index = static_cast<size_t>(
                FindShapeData(shape_data, body, body.GetShape()->GetSubShapeUserData(sub_shape), sub_shape) >> 32);
            const std::vector<SurfaceMaterial>& list = surfaces[body.GetID().GetIndex()];
            return shape_index < list.size() ? list[shape_index] : DEFAULT_SURFACE;
        }

        // Jolt は、当たりを調べる前に、重力と力を速度に足す。そのままだと、坂で止まった箱も滑って見える。
        // 足した分を引いた速度を返す。体の速度は書き換えない。
        [[nodiscard]] Velocity GetVelocityBeforeForces(const JPH::Body& body, JPH::Vec3Arg gravity, float delta_seconds)
        {
            Velocity velocity{body.GetLinearVelocity(), body.GetAngularVelocity()};
            if (!body.IsDynamic() || !body.IsActive())
            {
                return velocity;
            }
            const JPH::MotionProperties& motion = *body.GetMotionProperties();
            const float linear_scale = std::max(0.0f, 1.0f - motion.GetLinearDamping() * delta_seconds) * delta_seconds;
            const float angular_scale =
                std::max(0.0f, 1.0f - motion.GetAngularDamping() * delta_seconds) * delta_seconds;
            // 固定した軸には、Jolt が足していない。
            velocity.linear -= motion.LockTranslation(
                linear_scale * (motion.GetGravityFactor() * gravity +
                                motion.GetInverseMassUnchecked() * motion.GetAccumulatedForce()));
            velocity.angular -=
                motion.LockAngular(angular_scale * motion.MultiplyWorldSpaceInverseInertiaByVector(
                                                       body.GetRotation(), motion.GetAccumulatedTorque()));
            return velocity;
        }
    }

    SurfaceContactListener::SurfaceContactListener(const SurfaceTable& surfaces, const ShapeDataTable& shape_data,
                                                   ContactCollector& contacts)
        : surfaces(surfaces), shape_data(shape_data), contacts(contacts)
    {
    }

    void SurfaceContactListener::SetStep(const Vector3& step_gravity, float step_seconds)
    {
        this->gravity = step_gravity;
        this->delta_seconds = step_seconds;
    }

    void SurfaceContactListener::OnContactAdded(const JPH::Body& body_a, const JPH::Body& body_b,
                                                const JPH::ContactManifold& manifold, JPH::ContactSettings& settings)
    {
        this->Apply(body_a, body_b, manifold, settings);
        this->contacts.AddManifold(body_a, body_b, manifold);
    }

    void SurfaceContactListener::OnContactPersisted(const JPH::Body& body_a, const JPH::Body& body_b,
                                                    const JPH::ContactManifold& manifold,
                                                    JPH::ContactSettings& settings)
    {
        this->Apply(body_a, body_b, manifold, settings);
        this->contacts.AddManifold(body_a, body_b, manifold);
    }

    void SurfaceContactListener::Apply(const JPH::Body& body_a, const JPH::Body& body_b,
                                       const JPH::ContactManifold& manifold, JPH::ContactSettings& settings) const
    {
        const SurfaceMaterial& surface_a = FindSurface(this->surfaces, this->shape_data, body_a, manifold.mSubShapeID1);
        const SurfaceMaterial& surface_b = FindSurface(this->surfaces, this->shape_data, body_b, manifold.mSubShapeID2);

        const JPH::Vec3 jolt_gravity(this->gravity.x, this->gravity.y, this->gravity.z);
        const Velocity velocity_a = GetVelocityBeforeForces(body_a, jolt_gravity, this->delta_seconds);
        const Velocity velocity_b = GetVelocityBeforeForces(body_b, jolt_gravity, this->delta_seconds);
        const JPH::RVec3 center_a = body_a.GetCenterOfMassPosition();
        const JPH::RVec3 center_b = body_b.GetCenterOfMassPosition();
        const JPH::Vec3 normal = manifold.mWorldSpaceNormal;
        // Jolt の摩擦は接触面ごとに 1 つなので、接触点の最大を使う。平均だと、その場で回る箱が 0 になる。
        float max_slide_speed_squared = 0.0f;
        for (JPH::uint i = 0; i < manifold.mRelativeContactPointsOn1.size(); ++i)
        {
            const JPH::RVec3 point = manifold.GetWorldSpaceContactPointOn1(i);
            const JPH::Vec3 relative = velocity_a.linear + velocity_a.angular.Cross(JPH::Vec3(point - center_a)) -
                                       velocity_b.linear - velocity_b.angular.Cross(JPH::Vec3(point - center_b));
            const JPH::Vec3 slide = relative - normal * relative.Dot(normal);
            max_slide_speed_squared = std::max(max_slide_speed_squared, slide.LengthSq());
        }

        const bool is_sliding = max_slide_speed_squared >= STATIC_FRICTION_SPEED * STATIC_FRICTION_SPEED;
        settings.mCombinedFriction =
            CombineValues(is_sliding ? surface_a.dynamic_friction : surface_a.static_friction,
                          is_sliding ? surface_b.dynamic_friction : surface_b.static_friction,
                          SelectCombineMode(surface_a.friction_combine, surface_b.friction_combine));
        settings.mCombinedRestitution =
            CombineValues(surface_a.bounciness, surface_b.bounciness,
                          SelectCombineMode(surface_a.bounce_combine, surface_b.bounce_combine));
    }
}
