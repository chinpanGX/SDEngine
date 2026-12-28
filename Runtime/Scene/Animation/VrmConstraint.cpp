#include "pch.h"

#include "Scene/Animation/VrmConstraint.h"

#include <algorithm>
#include <optional>

#include "Scene/Animation/AnimatorBones.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr float OPPOSITE_DOT = -0.999999f;
        constexpr float MIN_DISTANCE = 1e-6f;
        // X 軸との外積がこれより短ければ、X 軸とほぼ平行なので、Y 軸を使う。
        constexpr float MIN_PERPENDICULAR_LENGTH = 1e-3f;

        DirectX::XMVECTOR Load(const Float4& q)
        {
            return DirectX::XMVectorSet(q.x, q.y, q.z, q.w);
        }

        DirectX::XMVECTOR Load(const Quaternion& q)
        {
            return DirectX::XMVectorSet(q.x, q.y, q.z, q.w);
        }

        DirectX::XMVECTOR Load(const Float3& v)
        {
            return DirectX::XMVectorSet(v.x, v.y, v.z, 0.0f);
        }

        DirectX::XMVECTOR Load(const Vector3& v)
        {
            return DirectX::XMVectorSet(v.x, v.y, v.z, 0.0f);
        }

        Float4 StoreRotation(DirectX::FXMVECTOR q)
        {
            DirectX::XMFLOAT4 v;
            DirectX::XMStoreFloat4(&v, DirectX::XMQuaternionNormalize(q));
            return {v.x, v.y, v.z, v.w};
        }

        Float3 StorePosition(DirectX::FXMVECTOR p)
        {
            DirectX::XMFLOAT3 v;
            DirectX::XMStoreFloat3(&v, p);
            return {v.x, v.y, v.z};
        }

        // 列ベクトルの積（right を先に当てる）。XMQuaternionMultiply は、左の引数を先に当てる。
        DirectX::XMVECTOR Compose(DirectX::FXMVECTOR left, DirectX::FXMVECTOR right)
        {
            return DirectX::XMQuaternionMultiply(right, left);
        }

        // from を to に重ねる、最小の回転。どちらも長さ 1。
        DirectX::XMVECTOR RotationBetween(DirectX::FXMVECTOR from, DirectX::FXMVECTOR to)
        {
            const float dot = DirectX::XMVectorGetX(DirectX::XMVector3Dot(from, to));
            if (dot < OPPOSITE_DOT)
            {
                // 真逆では、回す軸が 1 つに決まらない。from に垂直な軸を選ぶ。
                DirectX::XMVECTOR axis = DirectX::XMVector3Cross(from, DirectX::XMVectorSet(1, 0, 0, 0));
                if (DirectX::XMVectorGetX(DirectX::XMVector3Length(axis)) < MIN_PERPENDICULAR_LENGTH)
                {
                    axis = DirectX::XMVector3Cross(from, DirectX::XMVectorSet(0, 1, 0, 0));
                }
                // 180 度の回転は、w が 0 で、xyz が軸。
                return DirectX::XMVectorSetW(DirectX::XMVector3Normalize(axis), 0.0f);
            }
            const DirectX::XMVECTOR cross = DirectX::XMVector3Cross(from, to);
            return DirectX::XMQuaternionNormalize(DirectX::XMVectorSetW(cross, 1.0f + dot));
        }

        Float4 BlendFromRest(const VrmConstraintRest& rest, DirectX::FXMVECTOR target)
        {
            return StoreRotation(DirectX::XMQuaternionSlerp(
                Load(rest.rest_rotation), DirectX::XMQuaternionNormalize(target), rest.constraint.weight));
        }

        // root から見た、骨の位置と、骨の親の回転。
        struct BoneSpace
        {
            Float3 position;
            Float4 parent_rotation;
        };

        // LocalToWorld は、TransformSystem が動くまで前のフレームの値なので、親をたどって求める。
        BoneSpace FindBoneSpace(Scene& scene, Entity root, Entity bone)
        {
            DirectX::XMVECTOR position = Load(bone.Read<Transform>().local_position);
            DirectX::XMVECTOR rotation = DirectX::XMQuaternionIdentity();
            const Guid root_guid = root.GetGuid();
            std::optional<Entity> current = bone;
            while (current->Has<Parent>())
            {
                const Guid parent = current->Read<Parent>().parent;
                current = parent == root_guid ? std::nullopt : scene.FindEntity(parent);
                if (!current)
                {
                    break;
                }
                if (current->Has<Transform>())
                {
                    const Transform& transform = current->Read<Transform>();
                    const DirectX::XMVECTOR parent_rotation = Load(transform.local_rotation);
                    const DirectX::XMVECTOR scaled = DirectX::XMVectorMultiply(Load(transform.local_scale), position);
                    position = DirectX::XMVectorAdd(Load(transform.local_position),
                                                    DirectX::XMVector3Rotate(scaled, parent_rotation));
                    rotation = Compose(parent_rotation, rotation);
                }
            }
            return {StorePosition(position), StoreRotation(rotation)};
        }

        const AnimatorBone* FindBone(std::span<const AnimatorBone> bones, const AssetRef& vrm, uint32_t node)
        {
            const auto found = std::ranges::find_if(bones, [&](const AnimatorBone& bone) {
                return bone.reference.vrm == vrm && bone.reference.node_index == static_cast<int32_t>(node);
            });
            return found == bones.end() ? nullptr : &*found;
        }
    }

    Float4 SolveRollConstraint(const VrmConstraintRest& rest, const Float4& source_rotation)
    {
        const DirectX::XMVECTOR bone_rest = Load(rest.rest_rotation);
        // 相手の回転の変化を、動かす骨の初めの向きから見た値にする。
        const DirectX::XMVECTOR source_change =
            Compose(Load(source_rotation), DirectX::XMQuaternionInverse(Load(rest.source_rest_rotation)));
        const DirectX::XMVECTOR change =
            Compose(DirectX::XMQuaternionInverse(bone_rest), Compose(source_change, bone_rest));
        // 軸の向きを変える曲げを取り除くと、軸のまわりのねじりだけが残る。
        const DirectX::XMVECTOR axis = Load(rest.constraint.axis);
        const DirectX::XMVECTOR bend = RotationBetween(axis, DirectX::XMVector3Rotate(axis, change));
        const DirectX::XMVECTOR twist = Compose(DirectX::XMQuaternionInverse(bend), change);
        return BlendFromRest(rest, Compose(bone_rest, twist));
    }

    Float4 SolveRotationConstraint(const VrmConstraintRest& rest, const Float4& source_rotation)
    {
        const DirectX::XMVECTOR change =
            Compose(DirectX::XMQuaternionInverse(Load(rest.source_rest_rotation)), Load(source_rotation));
        return BlendFromRest(rest, Compose(Load(rest.rest_rotation), change));
    }

    Float4 SolveAimConstraint(const VrmConstraintRest& rest, const Float4& parent_rotation, const Float3& position,
                              const Float3& source_position)
    {
        const DirectX::XMVECTOR offset = DirectX::XMVectorSubtract(Load(source_position), Load(position));
        if (DirectX::XMVectorGetX(DirectX::XMVector3Length(offset)) <= MIN_DISTANCE)
        {
            return rest.rest_rotation;
        }
        const DirectX::XMVECTOR parent = Load(parent_rotation);
        const DirectX::XMVECTOR unaimed = Compose(parent, Load(rest.rest_rotation));
        const DirectX::XMVECTOR from =
            DirectX::XMVector3Normalize(DirectX::XMVector3Rotate(Load(rest.constraint.axis), unaimed));
        const DirectX::XMVECTOR aimed = Compose(RotationBetween(from, DirectX::XMVector3Normalize(offset)), unaimed);
        return BlendFromRest(rest, Compose(DirectX::XMQuaternionInverse(parent), aimed));
    }

    void BindVrmConstraints(std::span<const AnimatorBone> bones, const AssetRef& vrm,
                            std::span<const VrmConstraintRest> constraints, std::vector<VrmConstraintTarget>& out)
    {
        out.clear();
        for (size_t i = 0; i < constraints.size(); ++i)
        {
            const AnimatorBone* bone = FindBone(bones, vrm, constraints[i].constraint.node);
            const AnimatorBone* source = FindBone(bones, vrm, constraints[i].constraint.source);
            if (bone != nullptr && source != nullptr)
            {
                out.push_back({bone->entity, source->entity, static_cast<uint32_t>(i)});
            }
        }
    }

    void ApplyVrmConstraints(Scene& scene, Entity root, std::span<const VrmConstraintRest> constraints,
                             std::span<const VrmConstraintTarget> targets)
    {
        for (const VrmConstraintTarget& target : targets)
        {
            const std::optional<Entity> bone = scene.FindEntity(target.entity);
            const std::optional<Entity> source = scene.FindEntity(target.source);
            if (!bone || !bone->Has<Transform>() || !source || !source->Has<Transform>())
            {
                continue;
            }
            const VrmConstraintRest& rest = constraints[target.constraint];
            const Quaternion& s = source->Read<Transform>().local_rotation;
            const Float4 source_rotation = {s.x, s.y, s.z, s.w};
            Float4 result;
            switch (rest.constraint.type)
            {
            case Asset::VrmConstraintType::Roll:
                result = SolveRollConstraint(rest, source_rotation);
                break;
            case Asset::VrmConstraintType::Aim: {
                const BoneSpace space = FindBoneSpace(scene, root, *bone);
                result = SolveAimConstraint(rest, space.parent_rotation, space.position,
                                            FindBoneSpace(scene, root, *source).position);
                break;
            }
            case Asset::VrmConstraintType::Rotation:
                result = SolveRotationConstraint(rest, source_rotation);
                break;
            }
            // あとの制約が、この値を読む。
            bone->Get<Transform>().local_rotation = {result.x, result.y, result.z, result.w};
        }
    }
}
