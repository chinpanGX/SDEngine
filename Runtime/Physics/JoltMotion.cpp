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

#include <algorithm>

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

        // 回る速さが MAX_LINEAR_VELOCITY を超えない大きさまでの torque。seconds は、torque を加える時間。
        [[nodiscard]] JPH::Vec3 LimitTorque(const JPH::Body& body, const Vector3& torque, double seconds)
        {
            const JPH::Vec3 unit = ScaleWithLimit(ToJolt(torque), 1.0, 1.0);
            const double response =
                static_cast<double>(body.GetMotionProperties()
                                        ->MultiplyWorldSpaceInverseInertiaByVector(body.GetRotation(), unit)
                                        .Length()) *
                seconds;
            return ScaleWithLimit(ToJolt(torque), 1.0, response > 0.0 ? MAX_LINEAR_VELOCITY / response : 1.0e37);
        }
    }

    JPH::Vec3 ScaleWithLimit(JPH::Vec3Arg value, double scale, double limit)
    {
        std::array<double, AXIS_COUNT> scaled{};
        double length_squared = 0.0;
        for (uint32_t axis = 0; axis < AXIS_COUNT; ++axis)
        {
            scaled[axis] = std::clamp(static_cast<double>(value[axis]), -1.0e38, 1.0e38) * scale;
            length_squared += scaled[axis] * scaled[axis];
        }
        const double length = std::sqrt(length_squared);
        const double ratio = length > limit ? limit / length : 1.0;
        return JPH::Vec3(static_cast<float>(scaled[0] * ratio), static_cast<float>(scaled[1] * ratio),
                         static_cast<float>(scaled[2] * ratio));
    }

    JPH::EMotionType PhysicsWorld::Impl::GetJoltMotionType(const BodyDesc& desc)
    {
        if (desc.motion == BodyMotion::Static)
        {
            return JPH::EMotionType::Static;
        }
        // 固定していても、MoveKinematicBody で回るか動くため。
        if (desc.motion == BodyMotion::Kinematic)
        {
            return JPH::EMotionType::Kinematic;
        }
        bool is_fully_frozen = true;
        for (uint32_t axis = 0; axis < AXIS_COUNT; ++axis)
        {
            is_fully_frozen = is_fully_frozen && desc.freeze_position[axis] && desc.freeze_rotation[axis];
        }
        return is_fully_frozen ? JPH::EMotionType::Static : JPH::EMotionType::Dynamic;
    }

    JPH::ObjectLayer PhysicsWorld::Impl::MakeObjectLayer(JPH::ObjectLayer layer, JPH::EMotionType motion_type)
    {
        const JPH::ObjectLayer flag = motion_type == JPH::EMotionType::Static ? JPH::ObjectLayer(0) : MOVING_FLAG;
        return static_cast<JPH::ObjectLayer>((layer & LAYER_MASK) | flag);
    }

    JPH::Vec3 PhysicsWorld::Impl::RemoveFrozenAngularVelocity(const BodyDesc& desc, JPH::QuatArg rotation,
                                                              JPH::Vec3Arg angular_velocity)
    {
        if (CountFrozenRotationAxes(desc) == 0)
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

    JPH::Vec3 PhysicsWorld::Impl::ReplaceFrozenPosition(const BodyDesc& desc, JPH::Vec3Arg value,
                                                        JPH::Vec3Arg replacement)
    {
        JPH::Vec3 result = value;
        for (uint32_t axis = 0; axis < AXIS_COUNT; ++axis)
        {
            if (desc.freeze_position[axis])
            {
                result.SetComponent(axis, replacement[axis]);
            }
        }
        return result;
    }

    void PhysicsWorld::Impl::ApplyMass(JPH::Body& body, const BodyDesc& desc, bool is_trigger_only)
    {
        // Static の体は質量を使わない。動く体に変わるときに、もう一度ここを通る。
        if (body.IsStatic())
        {
            return;
        }
        JPH::MotionProperties* const motion = body.GetMotionProperties();
        JPH::MassProperties mass = body.GetShape()->GetMassProperties();
        // 三角形の形と平らな凸の形は、質量が 0。ScaleToMass に渡すと、0 で割る。
        if (is_trigger_only || mass.mMass <= 0.0f)
        {
            // ScaleToMass は、慣性にも質量を掛ける。Trigger だけの体の慣性は、質量に関係なく決まった値にする。
            mass.mMass = desc.mass;
            mass.mInertia = JPH::Mat44::sIdentity();
        }
        else
        {
            mass.ScaleToMass(desc.mass);
        }
        if (desc.motion == BodyMotion::Kinematic)
        {
            // Body::MoveKinematic は、許さない軸の動きを捨てる。固定した回転の軸も、行き先までは回すため、全部を許す。
            motion->SetMassProperties(JPH::EAllowedDOFs::All, mass);
            motion->SetAngularVelocityClamped(
                RemoveFrozenAngularVelocity(desc, body.GetRotation(), motion->GetAngularVelocity()));
            return;
        }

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
        // 上限の速さを回すと、丸めで上限を超えることがある。
        motion->SetAngularVelocityClamped(
            RemoveFrozenAngularVelocity(desc, body.GetRotation(), motion->GetAngularVelocity()));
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
        // 1 刻みに 1 rad を超える行き先にも着くように、Kinematic の体は止めない。
        motion->SetMaxAngularVelocity(desc.motion == BodyMotion::Kinematic ? MAX_LINEAR_VELOCITY
                                                                           : MAX_ANGULAR_VELOCITY);
        motion->SetLinearDamping(desc.linear_damping);
        motion->SetAngularDamping(desc.angular_damping);
        motion->SetGravityFactor(desc.use_gravity ? 1.0f : 0.0f);
        body_interface.SetMotionQuality(id, desc.is_continuous ? JPH::EMotionQuality::LinearCast
                                                               : JPH::EMotionQuality::Discrete);
        ApplyMass(body, desc, this->records[id.GetIndex()].is_trigger_only);
    }

    void PhysicsWorld::Impl::ApplyForces(JPH::Body& body, const BodyDesc& desc, const BodyForces& forces,
                                         float delta_seconds)
    {
        const double mass = desc.mass;
        const double force_limit = std::min(1.0e37, MAX_LINEAR_VELOCITY * mass / delta_seconds);
        // 続けて加える力は、Jolt に渡す。接触のリスナが、ためた力を引いて滑りを見分けるため。
        body.AddForce(ScaleWithLimit(ToJolt(forces.linear.force), 1.0, force_limit) +
                      ScaleWithLimit(ToJolt(forces.linear.acceleration), mass, force_limit));
        body.AddTorque(LimitTorque(body, forces.angular.force, delta_seconds));

        body.SetLinearVelocityClamped(body.GetLinearVelocity() +
                                      ScaleWithLimit(ToJolt(forces.linear.impulse), 1.0 / mass, MAX_LINEAR_VELOCITY) +
                                      ScaleWithLimit(ToJolt(forces.linear.velocity_change), 1.0, MAX_LINEAR_VELOCITY));
        const JPH::Vec3 angular =
            body.GetAngularVelocity() +
            body.GetMotionProperties()->MultiplyWorldSpaceInverseInertiaByVector(
                body.GetRotation(), LimitTorque(body, forces.angular.impulse, 1.0)) +
            ScaleWithLimit(ToJolt(forces.angular.velocity_change), 1.0, MAX_LINEAR_VELOCITY) +
            ScaleWithLimit(ToJolt(forces.angular.acceleration), delta_seconds, MAX_LINEAR_VELOCITY);
        body.SetAngularVelocityClamped(RemoveFrozenAngularVelocity(desc, body.GetRotation(), angular));
    }

    void PhysicsWorld::Impl::ListRecord(BodyRecord& record, uint32_t index)
    {
        if (!record.is_listed)
        {
            record.is_listed = true;
            this->active_records.push_back(index);
        }
    }

    void PhysicsWorld::Impl::ApplyCommands(float delta_seconds)
    {
        for (const uint32_t index : this->active_records)
        {
            BodyRecord& record = this->records[index];
            JPH::Body& body = this->GetBody(JPH::BodyID(record.id));
            if (record.desc.motion == BodyMotion::Kinematic)
            {
                const bool has_target = record.target_position.has_value() || record.target_rotation.has_value();
                if (has_target)
                {
                    const JPH::Vec3 current(body.GetPosition());
                    const JPH::Vec3 position = ReplaceFrozenPosition(
                        record.desc, record.target_position.has_value() ? ToJolt(*record.target_position) : current,
                        current);
                    const JPH::Quat rotation = record.target_rotation.has_value()
                                                   ? JPH::Quat(record.target_rotation->x, record.target_rotation->y,
                                                               record.target_rotation->z, record.target_rotation->w)
                                                   : body.GetRotation();
                    body.MoveKinematic(position, rotation, delta_seconds);
                    body.SetLinearVelocityClamped(ScaleWithLimit(body.GetLinearVelocity(), 1.0, MAX_LINEAR_VELOCITY));
                    record.target_position.reset();
                    record.target_rotation.reset();
                }
                else if (record.is_moving)
                {
                    body.SetLinearVelocity(JPH::Vec3::sZero());
                    body.SetAngularVelocity(JPH::Vec3::sZero());
                }
                record.is_moving = has_target;
            }
            else if (record.forces != BodyForces{})
            {
                // 力をためたあとに、全部を固定した体は、Jolt では動かない体になっている。
                if (!body.IsStatic())
                {
                    ApplyForces(body, record.desc, record.forces, delta_seconds);
                }
                record.forces = {};
            }
        }
    }

    void PhysicsWorld::Impl::FinishCommands()
    {
        std::erase_if(this->active_records, [this](uint32_t index) {
            BodyRecord& record = this->records[index];
            if (record.is_moving)
            {
                JPH::Body& body = this->GetBody(JPH::BodyID(record.id));
                // 先に消すと、固定した軸のまわりに回らない。
                body.SetAngularVelocityClamped(
                    RemoveFrozenAngularVelocity(record.desc, body.GetRotation(), body.GetAngularVelocity()));
            }
            record.awake_steps = static_cast<uint8_t>(std::max(0, record.awake_steps - 1));
            record.is_listed = record.is_moving || record.awake_steps != 0;
            return !record.is_listed;
        });
    }
}
