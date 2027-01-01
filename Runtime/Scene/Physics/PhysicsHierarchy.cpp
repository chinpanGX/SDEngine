#include "pch.h"
#include "Scene/Physics/PhysicsHierarchy.h"

#include "Scene/Physics/PhysicsScene.h"

#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/LocalToWorld.h"
#include "Scene/Physics/Rigidbody.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"
#include "Scene/TransformMath.h"

namespace SDEngine::Scene
{
    namespace
    {
        using DirectX::XMVECTOR;

        const DirectX::XMFLOAT4X4 IDENTITY{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                           0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};

        [[nodiscard]] XMVECTOR Load(const Quaternion& value)
        {
            return DirectX::XMVectorSet(value.x, value.y, value.z, value.w);
        }

        [[nodiscard]] Quaternion Store(XMVECTOR value)
        {
            DirectX::XMFLOAT4 stored;
            DirectX::XMStoreFloat4(&stored, value);
            return {stored.x, stored.y, stored.z, stored.w};
        }

        // ワールドの姿勢を、親から見たローカルの位置と回転に直す。
        [[nodiscard]] Physics::BodyPose ToLocalPose(const Physics::BodyPose& world_pose,
                                                    const DirectX::XMFLOAT4X4& parent_world,
                                                    const Quaternion& parent_rotation, const Vector3& parent_sign)
        {
            const XMVECTOR position = DirectX::XMVector3Transform(
                DirectX::XMVectorSet(world_pose.position.x, world_pose.position.y, world_pose.position.z, 0.0f),
                DirectX::XMMatrixInverse(nullptr, DirectX::XMLoadFloat4x4(&parent_world)));
            const Quaternion rotation = Store(DirectX::XMQuaternionMultiply(
                Load(world_pose.rotation), DirectX::XMQuaternionInverse(Load(parent_rotation))));
            return {{DirectX::XMVectorGetX(position), DirectX::XMVectorGetY(position), DirectX::XMVectorGetZ(position)},
                    MirrorRotation(rotation, parent_sign)};
        }

        [[nodiscard]] float Sign(float value)
        {
            return value < 0.0f ? -1.0f : 1.0f;
        }

        [[nodiscard]] bool IsFinite(const DirectX::XMFLOAT4X4& matrix, const Quaternion& rotation)
        {
            for (const auto& row : matrix.m)
            {
                for (const float value : row)
                {
                    if (!std::isfinite(value))
                    {
                        return false;
                    }
                }
            }
            return std::isfinite(rotation.x) && std::isfinite(rotation.y) && std::isfinite(rotation.z) &&
                   std::isfinite(rotation.w);
        }

        // parent_world は、親のワールドの行列。親が無ければ nullptr。
        [[nodiscard]] PhysicsProblem FindRigidbodyProblem(const Rigidbody& rigidbody, bool is_finite,
                                                          const DirectX::XMFLOAT4X4* parent_world)
        {
            if (!is_finite || !std::isfinite(rigidbody.mass) || !std::isfinite(rigidbody.linear_damping) ||
                !std::isfinite(rigidbody.angular_damping))
            {
                return PhysicsProblem::NotFinite;
            }
            if (rigidbody.mass <= 0.0f)
            {
                return PhysicsProblem::MassNotPositive;
            }
            // 逆行列の無い親の下では、ワールドの姿勢を親から見た値に直せない。
            if (parent_world != nullptr && !IsInvertible(*parent_world))
            {
                return PhysicsProblem::ParentScaleZero;
            }
            return PhysicsProblem::None;
        }

        [[nodiscard]] bool IsFiniteMatrix(const DirectX::XMFLOAT4X4& matrix)
        {
            for (const auto& row : matrix.m)
            {
                for (const float value : row)
                {
                    if (!std::isfinite(value))
                    {
                        return false;
                    }
                }
            }
            return true;
        }

        [[nodiscard]] std::optional<Entity> FindParent(Scene& scene, const Entity& entity)
        {
            return entity.Has<Parent>() ? scene.FindEntity(entity.Read<Parent>().parent) : std::nullopt;
        }

        // Transform の無いエンティティは、TransformSystem が親の行列をそのまま子に渡す。
        [[nodiscard]] DirectX::XMFLOAT4X4 FindWorld(Scene& scene, const Entity& entity)
        {
            std::optional<Entity> current = entity;
            while (current.has_value())
            {
                if (current->Has<LocalToWorld>())
                {
                    return current->Read<LocalToWorld>().matrix;
                }
                current = FindParent(scene, *current);
            }
            return IDENTITY;
        }
    }

    bool IsInvertible(const DirectX::XMFLOAT4X4& matrix)
    {
        const float determinant = DirectX::XMVectorGetX(DirectX::XMMatrixDeterminant(DirectX::XMLoadFloat4x4(&matrix)));
        return std::isfinite(determinant) && determinant != 0.0f;
    }

    const Rigidbody* FindOwnerRigidbody(Scene& scene, Entity entity)
    {
        std::optional<Entity> current = entity;
        while (current.has_value())
        {
            const std::optional<Entity> parent = FindParent(scene, *current);
            if (current->Has<Rigidbody>())
            {
                const Rigidbody& rigidbody = current->Read<Rigidbody>();
                const DirectX::XMFLOAT4X4 world = FindWorld(scene, *current);
                const DirectX::XMFLOAT4X4 parent_world = parent.has_value() ? FindWorld(scene, *parent) : IDENTITY;
                if (FindRigidbodyProblem(rigidbody, IsFiniteMatrix(world),
                                         parent.has_value() ? &parent_world : nullptr) == PhysicsProblem::None)
                {
                    return &rigidbody;
                }
            }
            current = parent;
        }
        return nullptr;
    }

    DirectX::XMFLOAT4X4 MakeBodyScale(const PhysicsNode& node)
    {
        DirectX::XMFLOAT4X4 linear = node.world;
        linear._41 = 0.0f;
        linear._42 = 0.0f;
        linear._43 = 0.0f;
        DirectX::XMFLOAT4X4 inverse_rotation;
        DirectX::XMStoreFloat4x4(&inverse_rotation, DirectX::XMMatrixRotationQuaternion(
                                                        DirectX::XMQuaternionInverse(Load(node.world_rotation))));
        return MultiplyMatrices(linear, inverse_rotation);
    }

    std::span<PhysicsNode> PhysicsHierarchy::GetNodes() noexcept
    {
        return this->nodes;
    }

    DirectX::XMFLOAT4X4 PhysicsHierarchy::ComputePose(PhysicsNode& node) const
    {
        const PhysicsNode* parent = node.parent >= 0 ? &this->nodes[static_cast<size_t>(node.parent)] : nullptr;
        const DirectX::XMFLOAT4X4& parent_world = parent != nullptr ? parent->world : IDENTITY;
        const Quaternion parent_rotation = parent != nullptr ? parent->world_rotation : Quaternion{};
        const Vector3 parent_sign = parent != nullptr ? parent->sign : Vector3{1.0f, 1.0f, 1.0f};

        node.local = Transform{};
        // Transform を持たないエンティティは、変換なしとして扱う（TransformSystem と同じ）。
        if (!node.entity.Has<Transform>())
        {
            node.world = parent_world;
            node.world_rotation = parent_rotation;
            node.sign = parent_sign;
            return IDENTITY;
        }
        node.local = node.entity.Read<Transform>();
        const Transform& transform = node.local;
        const DirectX::XMFLOAT4X4 local =
            ComposeLocalMatrix(transform.local_scale, transform.local_rotation, transform.local_position);
        node.world = MultiplyMatrices(local, parent_world);
        node.world_rotation = ToWorldRotation(transform.local_rotation, parent_rotation, parent_sign);
        node.sign = {parent_sign.x * Sign(transform.local_scale.x), parent_sign.y * Sign(transform.local_scale.y),
                     parent_sign.z * Sign(transform.local_scale.z)};
        return local;
    }

    void PhysicsHierarchy::UpdatePose(uint32_t index)
    {
        static_cast<void>(this->ComputePose(this->nodes[index]));
    }

    Physics::BodyPose PhysicsHierarchy::GetWorldPose(uint32_t index) const
    {
        const PhysicsNode& node = this->nodes[index];
        return Physics::BodyPose{Vector3{node.world._41, node.world._42, node.world._43}, node.world_rotation};
    }

    void PhysicsHierarchy::WriteLocalPose(uint32_t index, const Physics::BodyPose& world_pose)
    {
        const PhysicsNode& node = this->nodes[index];
        if (!node.entity.Has<Transform>())
        {
            return;
        }
        Physics::BodyPose local_pose = world_pose;
        if (node.parent >= 0)
        {
            const PhysicsNode& parent = this->nodes[static_cast<size_t>(node.parent)];
            local_pose = ToLocalPose(world_pose, parent.world, parent.world_rotation, parent.sign);
        }
        Transform& transform = node.entity.Get<Transform>();
        transform.local_position = local_pose.position;
        transform.local_rotation = local_pose.rotation;
    }

    void PhysicsHierarchy::ResetDisplayPose(uint32_t index)
    {
        PhysicsNode& node = this->nodes[index];
        node.display_matrix = node.world;
        node.display_rotation = node.world_rotation;
        node.is_displaced = false;
    }

    void PhysicsHierarchy::SetDisplayPose(uint32_t index, const Physics::BodyPose& local_pose)
    {
        PhysicsNode& node = this->nodes[index];
        const PhysicsNode* parent = node.parent >= 0 ? &this->nodes[static_cast<size_t>(node.parent)] : nullptr;
        node.display_matrix =
            MultiplyMatrices(ComposeLocalMatrix(node.local.local_scale, local_pose.rotation, local_pose.position),
                             parent != nullptr ? parent->display_matrix : IDENTITY);
        node.display_rotation =
            ToWorldRotation(local_pose.rotation, parent != nullptr ? parent->display_rotation : Quaternion{},
                            parent != nullptr ? parent->sign : Vector3{1.0f, 1.0f, 1.0f});
        node.is_displaced = true;
    }

    Physics::BodyPose PhysicsHierarchy::ToDisplayLocalPose(uint32_t index, const Physics::BodyPose& world_pose) const
    {
        const PhysicsNode& node = this->nodes[index];
        if (node.parent < 0)
        {
            return world_pose;
        }
        const PhysicsNode& parent = this->nodes[static_cast<size_t>(node.parent)];
        return ToLocalPose(world_pose, parent.display_matrix, parent.display_rotation, parent.sign);
    }

    void PhysicsHierarchy::Build(Scene& scene, const PhysicsScene* kept_bodies)
    {
        this->nodes.clear();
        this->stack.clear();
        // 深さ優先で、積む数は多くてもエンティティの数なので、これで以後は確保しない。
        this->nodes.reserve(scene.GetEntityCount());
        this->stack.reserve(scene.GetEntityCount());

        const std::span<const Guid> roots = scene.GetRootGuids();
        for (auto it = roots.rbegin(); it != roots.rend(); ++it)
        {
            this->stack.push_back(Pending{*it, -1});
        }

        while (!this->stack.empty())
        {
            const Pending pending = this->stack.back();
            this->stack.pop_back();

            const std::optional<Entity> found = scene.FindEntity(pending.guid);
            Check(found.has_value(), "親子の表に、存在しないエンティティがある");
            const Entity entity = *found;
            const PhysicsNode* parent =
                pending.parent >= 0 ? &this->nodes[static_cast<size_t>(pending.parent)] : nullptr;

            PhysicsNode node{
                .entity = entity, .guid = pending.guid, .parent = pending.parent, .world = IDENTITY, .chain = IDENTITY};
            const DirectX::XMFLOAT4X4 local = this->ComputePose(node);
            node.is_finite = IsFinite(node.world, node.world_rotation);
            node.is_active = (parent == nullptr || parent->is_active) &&
                             (!entity.Has<EntityInfo>() || entity.Read<EntityInfo>().is_active);
            node.active_revision =
                std::max(parent != nullptr ? parent->active_revision : uint64_t{0},
                         entity.Has<EntityInfo>() ? entity.Read<EntityInfo>().is_active.GetRevision() : uint64_t{0});
            if (node.is_active && entity.Has<Rigidbody>())
            {
                node.rigidbody_problem = FindRigidbodyProblem(entity.Read<Rigidbody>(), node.is_finite,
                                                              parent != nullptr ? &parent->world : nullptr);
                node.has_rigidbody = node.rigidbody_problem == PhysicsProblem::None ||
                                     (kept_bodies != nullptr && kept_bodies->FindRigidbody(pending.guid).has_value());
            }
            const int32_t index = static_cast<int32_t>(this->nodes.size());
            if (node.has_rigidbody)
            {
                node.owner = index;
            }
            else if (parent != nullptr && parent->owner >= 0)
            {
                node.owner = parent->owner;
                node.chain = MultiplyMatrices(local, parent->chain);
            }
            this->nodes.push_back(node);

            if (entity.Has<Children>())
            {
                const std::vector<Guid>& children = entity.Read<Children>().children;
                for (auto it = children.rbegin(); it != children.rend(); ++it)
                {
                    this->stack.push_back(Pending{*it, index});
                }
            }
        }
    }
}
