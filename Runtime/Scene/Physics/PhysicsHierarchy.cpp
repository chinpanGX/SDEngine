#include "pch.h"
#include "Scene/Physics/PhysicsHierarchy.h"

#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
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

        // 鏡写しの親の下では、回転の向きが軸ごとに逆になる。2 回掛けると元に戻る。
        [[nodiscard]] Quaternion Mirror(const Quaternion& rotation, const Vector3& sign)
        {
            return {rotation.x * sign.y * sign.z, rotation.y * sign.x * sign.z, rotation.z * sign.x * sign.y,
                    rotation.w};
        }

        // ComposeLocalMatrix と同じ正規化。全部が 0 の回転は、行列の側が「回転なし」として扱うので、合わせる。
        [[nodiscard]] Quaternion NormalizeRotation(const Quaternion& rotation)
        {
            const Quaternion normalized = Store(DirectX::XMQuaternionNormalize(Load(rotation)));
            if (normalized.x == 0.0f && normalized.y == 0.0f && normalized.z == 0.0f && normalized.w == 0.0f)
            {
                return Quaternion{0.0f, 0.0f, 0.0f, 1.0f};
            }
            return normalized;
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

        [[nodiscard]] bool IsInvertible(const DirectX::XMFLOAT4X4& matrix)
        {
            const float determinant =
                DirectX::XMVectorGetX(DirectX::XMMatrixDeterminant(DirectX::XMLoadFloat4x4(&matrix)));
            return std::isfinite(determinant) && determinant != 0.0f;
        }

        [[nodiscard]] PhysicsProblem FindRigidbodyProblem(const Rigidbody& rigidbody, const PhysicsNode& node,
                                                          const PhysicsNode* parent)
        {
            if (!node.is_finite || !std::isfinite(rigidbody.mass) || !std::isfinite(rigidbody.linear_damping) ||
                !std::isfinite(rigidbody.angular_damping))
            {
                return PhysicsProblem::NotFinite;
            }
            if (rigidbody.mass <= 0.0f)
            {
                return PhysicsProblem::MassNotPositive;
            }
            // 逆行列の無い親の下では、ワールドの姿勢を親から見た値に直せない。
            if (parent != nullptr && !IsInvertible(parent->world))
            {
                return PhysicsProblem::ParentScaleZero;
            }
            return PhysicsProblem::None;
        }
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

        // Transform を持たないエンティティは、変換なしとして扱う（TransformSystem と同じ）。
        if (!node.entity.Has<Transform>())
        {
            node.world = parent_world;
            node.world_rotation = parent_rotation;
            node.sign = parent_sign;
            return IDENTITY;
        }
        const Transform& transform = node.entity.Read<Transform>();
        const DirectX::XMFLOAT4X4 local =
            ComposeLocalMatrix(transform.local_scale, transform.local_rotation, transform.local_position);
        node.world = MultiplyMatrices(local, parent_world);
        const Quaternion local_rotation = Mirror(NormalizeRotation(transform.local_rotation), parent_sign);
        node.world_rotation = Store(DirectX::XMQuaternionMultiply(Load(local_rotation), Load(parent_rotation)));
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
        Vector3 position = world_pose.position;
        Quaternion rotation = world_pose.rotation;
        if (node.parent >= 0)
        {
            const PhysicsNode& parent = this->nodes[static_cast<size_t>(node.parent)];
            const XMVECTOR local_position = DirectX::XMVector3Transform(
                DirectX::XMVectorSet(position.x, position.y, position.z, 0.0f),
                DirectX::XMMatrixInverse(nullptr, DirectX::XMLoadFloat4x4(&parent.world)));
            position = {DirectX::XMVectorGetX(local_position), DirectX::XMVectorGetY(local_position),
                        DirectX::XMVectorGetZ(local_position)};
            rotation = Mirror(Store(DirectX::XMQuaternionMultiply(
                                  Load(rotation), DirectX::XMQuaternionInverse(Load(parent.world_rotation)))),
                              parent.sign);
        }
        Transform& transform = node.entity.Get<Transform>();
        transform.local_position = position;
        transform.local_rotation = rotation;
    }

    void PhysicsHierarchy::Build(Scene& scene)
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

            PhysicsNode node{.entity = entity, .parent = pending.parent, .world = IDENTITY, .chain = IDENTITY};
            const DirectX::XMFLOAT4X4 local = this->ComputePose(node);
            node.is_finite = IsFinite(node.world, node.world_rotation);
            node.is_active = (parent == nullptr || parent->is_active) &&
                             (!entity.Has<EntityInfo>() || entity.Read<EntityInfo>().is_active);
            if (node.is_active && entity.Has<Rigidbody>())
            {
                node.rigidbody_problem = FindRigidbodyProblem(entity.Read<Rigidbody>(), node, parent);
                node.has_rigidbody = node.rigidbody_problem == PhysicsProblem::None;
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
