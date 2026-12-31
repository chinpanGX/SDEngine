#include "pch.h"
#include "Scene/Physics/RigidbodyControl.h"

#include "Core/Log.h"
#include "Scene/Hierarchy.h"
#include "Scene/Physics/PhysicsScene.h"
#include "Scene/Physics/Rigidbody.h"
#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    namespace
    {
        [[nodiscard]] bool IsFinite(const Vector3& value)
        {
            return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
        }

        [[nodiscard]] bool IsFinite(const Quaternion& value)
        {
            return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z) && std::isfinite(value.w);
        }

        [[nodiscard]] bool CanUse(Scene& scene, const Entity& entity)
        {
            return entity.IsValid() && entity.Has<Rigidbody>() && IsActiveInHierarchy(scene, entity);
        }

        [[nodiscard]] bool IsKinematic(const Entity& entity)
        {
            return entity.Read<Rigidbody>().is_kinematic;
        }

        void WarnOnce(PhysicsScene& physics, RigidbodyWarning warning, std::string_view text)
        {
            if (physics.MarkWarning(warning))
            {
                LogWarning("Physics", std::format("RigidbodyControl: {}。何もしない。", text));
            }
        }

        // 書けない相手か、使えない値なら nullptr。
        [[nodiscard]] PhysicsScene* FindTarget(Scene& scene, const Entity& entity, bool is_finite = true)
        {
            if (!CanUse(scene, entity))
            {
                return nullptr;
            }
            PhysicsScene& physics = scene.GetOrCreatePhysicsScene();
            if (!is_finite)
            {
                WarnOnce(physics, RigidbodyWarning::InvalidValue, "数でない値か無限大を渡した");
                return nullptr;
            }
            return &physics;
        }

        // 世界の動き方を is_kinematic に合わせてから、体を返す。体がまだ無ければ nullopt。
        [[nodiscard]] std::optional<Physics::BodyId> FindSyncedBody(PhysicsScene& physics, const Entity& entity)
        {
            const std::optional<RigidbodyBody> body = physics.FindRigidbody(entity.GetGuid());
            if (!body.has_value())
            {
                return std::nullopt;
            }
            physics.SyncMotion(entity.GetGuid(), IsKinematic(entity));
            return body->id;
        }

        // 今の is_kinematic と合わない行は、捨てる値しか持たないので、無いのと同じに読む。
        [[nodiscard]] const EarlyMotion* FindCurrentEarlyMotion(const PhysicsScene* physics, const Entity& entity)
        {
            const EarlyMotion* const motion = physics == nullptr ? nullptr : physics->FindEarlyMotion(entity.GetGuid());
            return motion != nullptr && motion->is_kinematic == IsKinematic(entity) ? motion : nullptr;
        }

        [[nodiscard]] Physics::BodyVelocity ReadVelocity(Scene& scene, const Entity& entity)
        {
            if (!CanUse(scene, entity))
            {
                return {};
            }
            PhysicsScene* const physics = scene.GetPhysicsScene();
            if (physics != nullptr)
            {
                if (const std::optional<RigidbodyBody> body = physics->FindRigidbody(entity.GetGuid()))
                {
                    return physics->GetWorld().GetBodyVelocity(body->id);
                }
            }
            const EarlyMotion* const motion = FindCurrentEarlyMotion(physics, entity);
            if (motion == nullptr)
            {
                return {};
            }
            return {motion->linear_velocity.value_or(Vector3{}), motion->angular_velocity.value_or(Vector3{})};
        }

        [[nodiscard]] Physics::ForceTotals MakeTotals(const Vector3& value, ForceMode mode)
        {
            switch (mode)
            {
            case ForceMode::Force:
                return {.force = value};
            case ForceMode::Impulse:
                return {.impulse = value};
            case ForceMode::VelocityChange:
                return {.velocity_change = value};
            case ForceMode::Acceleration:
                return {.acceleration = value};
            }
            return {};
        }

        void AddForces(PhysicsScene* physics, const Entity& entity, const Physics::BodyForces& forces)
        {
            if (physics == nullptr || IsKinematic(entity))
            {
                return;
            }
            if (const std::optional<Physics::BodyId> body = FindSyncedBody(*physics, entity))
            {
                physics->GetWorld().AddBodyForces(*body, forces);
            }
            else if (forces != Physics::BodyForces{})
            {
                EarlyMotion& motion = physics->GetEarlyMotion(entity.GetGuid(), false);
                motion.forces.Add(forces);
                motion.is_asleep = false;
            }
        }

        // 空のほうの速度は残す。
        void SetVelocity(PhysicsScene* physics, const Entity& entity, const std::optional<Vector3>& linear,
                         const std::optional<Vector3>& angular)
        {
            if (physics == nullptr)
            {
                return;
            }
            if (IsKinematic(entity))
            {
                WarnOnce(*physics, RigidbodyWarning::KinematicVelocity, "Kinematic の体の速度を書いた");
                return;
            }
            if (const std::optional<Physics::BodyId> body = FindSyncedBody(*physics, entity))
            {
                Physics::PhysicsWorld& world = physics->GetWorld();
                const Physics::BodyVelocity velocity = world.GetBodyVelocity(*body);
                world.SetBodyVelocity(*body, {linear.value_or(velocity.linear), angular.value_or(velocity.angular)});
                // 0 を書いたときも起こす。
                world.WakeBody(*body);
                return;
            }
            EarlyMotion& motion = physics->GetEarlyMotion(entity.GetGuid(), false);
            (linear.has_value() ? motion.linear_velocity : motion.angular_velocity) =
                linear.has_value() ? linear : angular;
            motion.is_asleep = false;
        }

        // 空のほうは動かさない。
        void Move(PhysicsScene* physics, const Entity& entity, const std::optional<Vector3>& position,
                  const std::optional<Quaternion>& rotation)
        {
            if (physics == nullptr)
            {
                return;
            }
            const bool is_kinematic = IsKinematic(entity);
            if (const std::optional<Physics::BodyId> body = FindSyncedBody(*physics, entity))
            {
                Physics::PhysicsWorld& world = physics->GetWorld();
                if (is_kinematic)
                {
                    world.MoveKinematicBody(*body, position, rotation);
                    return;
                }
                const Physics::BodyPose pose = world.GetBodyPose(*body);
                world.SetBodyPose(*body, {position.value_or(pose.position), rotation.value_or(pose.rotation)});
                world.WakeBody(*body);
                return;
            }
            EarlyMotion& motion = physics->GetEarlyMotion(entity.GetGuid(), is_kinematic);
            if (position.has_value())
            {
                (is_kinematic ? motion.target_position : motion.placed_position) = position;
            }
            if (rotation.has_value())
            {
                (is_kinematic ? motion.target_rotation : motion.placed_rotation) = rotation;
            }
            motion.is_asleep = false;
        }
    }

    RigidbodyControl::RigidbodyControl(Scene& target_scene, Entity target_entity)
        : scene(target_scene), entity(target_entity)
    {
    }

    void RigidbodyControl::AddForce(const Vector3& force, ForceMode mode)
    {
        AddForces(FindTarget(this->scene, this->entity, IsFinite(force)), this->entity,
                  {.linear = MakeTotals(force, mode)});
    }

    void RigidbodyControl::AddTorque(const Vector3& torque, ForceMode mode)
    {
        AddForces(FindTarget(this->scene, this->entity, IsFinite(torque)), this->entity,
                  {.angular = MakeTotals(torque, mode)});
    }

    void RigidbodyControl::AddForceAtPosition(const Vector3& force, const Vector3& position, ForceMode mode)
    {
        PhysicsScene* const physics = FindTarget(this->scene, this->entity, IsFinite(force) && IsFinite(position));
        if (physics == nullptr || IsKinematic(this->entity))
        {
            return;
        }
        if (const std::optional<RigidbodyBody> body = physics->FindRigidbody(this->entity.GetGuid()))
        {
            const Vector3 center = physics->GetWorld().GetBodyCenterOfMass(body->id);
            const Vector3 arm{position.x - center.x, position.y - center.y, position.z - center.z};
            AddForces(
                physics, this->entity,
                {.linear = MakeTotals(force, mode), .angular = MakeTotals(Physics::ComputeMoment(arm, force), mode)});
        }
        else if (force != Vector3{})
        {
            EarlyMotion& motion = physics->GetEarlyMotion(this->entity.GetGuid(), false);
            motion.point_forces.Add({.linear = MakeTotals(force, mode),
                                     .angular = MakeTotals(Physics::ComputeMoment(position, force), mode)});
            motion.is_asleep = false;
        }
    }

    Vector3 RigidbodyControl::GetLinearVelocity() const
    {
        return ReadVelocity(this->scene, this->entity).linear;
    }

    void RigidbodyControl::SetLinearVelocity(const Vector3& velocity)
    {
        SetVelocity(FindTarget(this->scene, this->entity, IsFinite(velocity)), this->entity, velocity, std::nullopt);
    }

    Vector3 RigidbodyControl::GetAngularVelocity() const
    {
        return ReadVelocity(this->scene, this->entity).angular;
    }

    void RigidbodyControl::SetAngularVelocity(const Vector3& velocity)
    {
        SetVelocity(FindTarget(this->scene, this->entity, IsFinite(velocity)), this->entity, std::nullopt, velocity);
    }

    void RigidbodyControl::MovePosition(const Vector3& position)
    {
        Move(FindTarget(this->scene, this->entity, IsFinite(position)), this->entity, position, std::nullopt);
    }

    void RigidbodyControl::MoveRotation(const Quaternion& rotation)
    {
        Move(FindTarget(this->scene, this->entity, IsFinite(rotation)), this->entity, std::nullopt, rotation);
    }

    void RigidbodyControl::Sleep()
    {
        PhysicsScene* const physics = FindTarget(this->scene, this->entity);
        if (physics == nullptr || IsKinematic(this->entity))
        {
            return;
        }
        if (const std::optional<Physics::BodyId> body = FindSyncedBody(*physics, this->entity))
        {
            physics->GetWorld().SleepBody(*body);
            return;
        }
        EarlyMotion& motion = physics->GetEarlyMotion(this->entity.GetGuid(), false);
        motion = EarlyMotion{
            .placed_position = motion.placed_position, .placed_rotation = motion.placed_rotation, .is_asleep = true};
    }

    void RigidbodyControl::WakeUp()
    {
        PhysicsScene* const physics = FindTarget(this->scene, this->entity);
        if (physics == nullptr || IsKinematic(this->entity))
        {
            return;
        }
        if (const std::optional<Physics::BodyId> body = FindSyncedBody(*physics, this->entity))
        {
            physics->GetWorld().WakeBody(*body);
        }
        else if (physics->FindEarlyMotion(this->entity.GetGuid()) != nullptr)
        {
            physics->GetEarlyMotion(this->entity.GetGuid(), false).is_asleep = false;
        }
    }

    bool RigidbodyControl::IsSleeping() const
    {
        if (!CanUse(this->scene, this->entity))
        {
            return false;
        }
        const bool is_kinematic = IsKinematic(this->entity);
        PhysicsScene* const physics = this->scene.GetPhysicsScene();
        if (physics != nullptr)
        {
            if (const std::optional<RigidbodyBody> body = physics->FindRigidbody(this->entity.GetGuid()))
            {
                // 次の刻みで Kinematic になる体は止まり、やめる体は起きる。
                return is_kinematic == (body->motion == Physics::BodyMotion::Kinematic)
                           ? physics->GetWorld().IsBodySleeping(body->id)
                           : is_kinematic;
            }
        }
        const EarlyMotion* const motion = FindCurrentEarlyMotion(physics, this->entity);
        if (is_kinematic)
        {
            return motion == nullptr || (!motion->target_position.has_value() && !motion->target_rotation.has_value());
        }
        return motion != nullptr && motion->is_asleep;
    }
}
