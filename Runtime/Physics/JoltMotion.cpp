#include "pch.h"

#pragma warning(push, 0)
#include <Jolt/Jolt.h>

#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Geometry/AABox.h>
#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Body/BodyLockInterface.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>
#include <Jolt/Physics/Collision/SimShapeFilter.h>
#include <Jolt/Physics/EPhysicsUpdateError.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/MassProperties.h>
#include <Jolt/Physics/Body/MotionProperties.h>
#pragma warning(pop)

#include "Physics/PhysicsWorldImpl.h"

namespace SDEngine::Physics
{
    namespace
    {
        constexpr uint32_t AXIS_COUNT = 3;
        // 固有ベクトルが固定する軸に重なるとみなす内積。固定する軸は、固有ベクトルの 1 つになる。
        constexpr float FROZEN_AXIS_ALIGNMENT = 0.999f;

        [[nodiscard]] uint32_t CountFrozenRotationAxes(const BodyDesc& desc)
        {
            uint32_t count = 0;
            for (const bool is_frozen : desc.freeze_rotation)
            {
                count += is_frozen ? 1 : 0;
            }
            return count;
        }

        // 1 軸か 2 軸だけを固定するか。3 軸全部は、Jolt の自由度で止める。
        [[nodiscard]] bool HasPartlyFrozenRotation(const BodyDesc& desc)
        {
            const uint32_t count = CountFrozenRotationAxes(desc);
            return count == 1 || count == 2;
        }
    }

    JPH::EMotionType PhysicsWorld::Impl::GetJoltMotionType(const BodyDesc& desc)
    {
        if (desc.motion == BodyMotion::Static)
        {
            return JPH::EMotionType::Static;
        }
        bool is_fully_frozen = true;
        for (uint32_t axis = 0; axis < AXIS_COUNT; ++axis)
        {
            is_fully_frozen = is_fully_frozen && desc.freeze_position[axis] && desc.freeze_rotation[axis];
        }
        if (is_fully_frozen)
        {
            return JPH::EMotionType::Static;
        }
        return desc.motion == BodyMotion::Kinematic ? JPH::EMotionType::Kinematic : JPH::EMotionType::Dynamic;
    }

    JPH::ObjectLayer PhysicsWorld::Impl::MakeObjectLayer(JPH::ObjectLayer layer, JPH::EMotionType motion_type)
    {
        const JPH::ObjectLayer flag = motion_type == JPH::EMotionType::Static ? JPH::ObjectLayer(0) : MOVING_FLAG;
        return static_cast<JPH::ObjectLayer>((layer & LAYER_MASK) | flag);
    }

    JPH::Vec3 PhysicsWorld::Impl::RemoveFrozenAngularVelocity(const BodyDesc& desc, JPH::QuatArg rotation,
                                                              JPH::Vec3Arg angular_velocity)
    {
        if (!HasPartlyFrozenRotation(desc))
        {
            return angular_velocity;
        }
        JPH::Vec3 local = rotation.Conjugated() * angular_velocity;
        for (uint32_t axis = 0; axis < AXIS_COUNT; ++axis)
        {
            if (desc.freeze_rotation[axis])
            {
                local.SetComponent(axis, 0.0f);
            }
        }
        return rotation * local;
    }

    void PhysicsWorld::Impl::ApplyMass(JPH::Body& body, const BodyDesc& desc)
    {
        // Static の体は質量を使わない。動く体に変わるときに、もう一度ここを通る。
        if (body.IsStatic())
        {
            return;
        }
        JPH::MotionProperties* const motion = body.GetMotionProperties();
        JPH::MassProperties mass = body.GetShape()->GetMassProperties();
        mass.ScaleToMass(desc.mass);

        uint32_t allowed = 0;
        for (uint32_t axis = 0; axis < AXIS_COUNT; ++axis)
        {
            allowed |= desc.freeze_position[axis] ? 0u : (1u << axis);
        }
        // 回転は、3 軸全部を固定するときだけ Jolt の自由度で止める。Jolt の自由度はワールドの軸で、
        // 体のローカルの軸を 1 つか 2 つだけ止めることができない。
        if (CountFrozenRotationAxes(desc) != AXIS_COUNT)
        {
            allowed |= 0b111000u;
        }
        motion->SetMassProperties(static_cast<JPH::EAllowedDOFs>(allowed), mass);
        // 自由度を変えても、今の回る速さは残る。Jolt が固定した軸の速さを消すのは、速度を書くときだけ。
        motion->SetAngularVelocityClamped(motion->GetAngularVelocity());

        if (!HasPartlyFrozenRotation(desc))
        {
            return;
        }
        // 固定する軸を慣性から切り離してから分ける。こうすると、固定する軸が固有ベクトルの 1 つになる。
        for (uint32_t axis = 0; axis < AXIS_COUNT; ++axis)
        {
            if (!desc.freeze_rotation[axis])
            {
                continue;
            }
            for (uint32_t other = 0; other < AXIS_COUNT; ++other)
            {
                mass.mInertia(axis, other) = 0.0f;
                mass.mInertia(other, axis) = 0.0f;
            }
            mass.mInertia(axis, axis) = 1.0f;
        }
        JPH::Mat44 principal_axes;
        JPH::Vec3 diagonal;
        if (mass.DecomposePrincipalMomentsOfInertia(principal_axes, diagonal))
        {
            JPH::Vec3 inverse = diagonal.Reciprocal();
            for (uint32_t column = 0; column < AXIS_COUNT; ++column)
            {
                const JPH::Vec3 principal_axis = principal_axes.GetColumn3(column);
                for (uint32_t axis = 0; axis < AXIS_COUNT; ++axis)
                {
                    if (desc.freeze_rotation[axis] && std::abs(principal_axis[axis]) > FROZEN_AXIS_ALIGNMENT)
                    {
                        inverse.SetComponent(column, 0.0f);
                    }
                }
            }
            motion->SetInverseInertia(inverse, principal_axes.GetQuaternion());
        }
        // 逆慣性を 0 にしても、今の回る速さは残る。
        motion->SetAngularVelocity(RemoveFrozenAngularVelocity(desc, body.GetRotation(), motion->GetAngularVelocity()));
    }

    void PhysicsWorld::Impl::ApplyMotion(const JPH::BodyID& id, const BodyDesc& desc)
    {
        JPH::BodyInterface& body_interface = this->physics_system->GetBodyInterfaceNoLock();
        JPH::Body& body = this->GetBody(id);
        const JPH::EMotionType motion_type = GetJoltMotionType(desc);
        if (body.GetMotionType() != motion_type)
        {
            body_interface.SetMotionType(id, motion_type,
                                         motion_type == JPH::EMotionType::Static ? JPH::EActivation::DontActivate
                                                                                 : JPH::EActivation::Activate);
            // SetMotionType は BroadPhaseLayer を変えない。印を変えて、動く体の側へ移す。
            body_interface.SetObjectLayer(id, MakeObjectLayer(body.GetObjectLayer(), motion_type));
        }

        JPH::MotionProperties* const motion = body.GetMotionPropertiesUnchecked();
        motion->SetLinearDamping(desc.linear_damping);
        motion->SetAngularDamping(desc.angular_damping);
        motion->SetGravityFactor(desc.use_gravity ? 1.0f : 0.0f);
        body_interface.SetMotionQuality(id, desc.is_continuous ? JPH::EMotionQuality::LinearCast
                                                               : JPH::EMotionQuality::Discrete);
        ApplyMass(body, desc);
    }
}
