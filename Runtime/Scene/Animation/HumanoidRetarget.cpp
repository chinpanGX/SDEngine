#include "pch.h"

#include "Scene/Animation/HumanoidRetarget.h"

#include <algorithm>

namespace SDEngine::Scene
{
    namespace
    {
        DirectX::XMVECTOR Load(const Float4& q)
        {
            return DirectX::XMVectorSet(q.x, q.y, q.z, q.w);
        }

        Float4 Store(DirectX::FXMVECTOR q)
        {
            DirectX::XMFLOAT4 v;
            DirectX::XMStoreFloat4(&v, q);
            return {v.x, v.y, v.z, v.w};
        }

        // ノードのレストのワールド回転（祖先すべてのローカル回転の積）。親は子より後ろにありうるので、親をたどる。
        DirectX::XMVECTOR RestWorldRotation(const Asset::ModelData& model, int32_t node)
        {
            DirectX::XMVECTOR result = DirectX::XMQuaternionIdentity();
            size_t steps = 0;
            for (int32_t i = node; i >= 0 && static_cast<size_t>(i) < model.nodes.size() && steps <= model.nodes.size();
                 i = model.nodes[static_cast<size_t>(i)].parent, ++steps)
            {
                // 自分の回転を先に当て、そのあと親の回転（行ベクトルの規約）。
                result = DirectX::XMQuaternionMultiply(result, Load(model.nodes[static_cast<size_t>(i)].rotation));
            }
            return result;
        }
    }

    const HumanoidBoneRest* HumanoidRestPose::Find(const Asset::HumanoidBoneName& bone) const
    {
        const auto it =
            std::find_if(bones.begin(), bones.end(), [&](const HumanoidBoneRest& b) { return b.bone == bone; });
        return it == bones.end() ? nullptr : &*it;
    }

    HumanoidRestPose MakeHumanoidRestPose(const Asset::VrmModel& model)
    {
        HumanoidRestPose rest;
        const std::vector<Matrix4x4> world = model.model.ComputeWorldMatrices();
        rest.bones.reserve(model.humanoid_bones.size());
        for (const Asset::HumanoidBone& bone : model.humanoid_bones)
        {
            if (bone.node >= model.model.nodes.size())
            {
                continue;
            }
            const Asset::NodeData& node = model.model.nodes[bone.node];
            HumanoidBoneRest entry;
            entry.bone = bone.name;
            entry.node = bone.node;
            entry.local_rotation = node.rotation;
            entry.parent_world_rotation =
                node.parent >= 0 ? Store(RestWorldRotation(model.model, node.parent)) : Float4{0, 0, 0, 1};
            rest.bones.push_back(std::move(entry));
            if (bone.name == "hips")
            {
                rest.hips_height = world[bone.node].m[3][1];
            }
        }
        const std::vector<Asset::NodeData>& nodes = model.model.nodes;
        rest.constraints.reserve(model.node_constraints.size());
        for (const Asset::VrmNodeConstraint& constraint : model.node_constraints)
        {
            if (constraint.node < nodes.size() && constraint.source < nodes.size())
            {
                rest.constraints.push_back(
                    {constraint, nodes[constraint.node].rotation, nodes[constraint.source].rotation});
            }
        }
        return rest;
    }

    float ComputeHipsScale(const HumanoidRestPose& rest, const Asset::AnimationClip& clip)
    {
        // モデル側はワールドの y（親をたどった値）、.vrma 側はローカルの rest_translation.y。.vrma の hips
        // は根のノード（親の移動と回転が 0 と単位） なのでローカルとワールドが同じになる（同梱の .vrma
        // でのレストの回転が単位であることと、比が約 0.9662 になることを HumanoidRetargetTests で確かめる）。
        const auto it = std::find_if(clip.tracks.begin(), clip.tracks.end(),
                                     [](const Asset::BoneTrack& track) { return track.bone == "hips"; });
        if (it == clip.tracks.end() || !(it->rest_translation.y > 0.0f))
        {
            return 1.0f;
        }
        return rest.hips_height / it->rest_translation.y;
    }

    Float4 RetargetRotation(const HumanoidBoneRest& rest, const Float4& normalized)
    {
        using namespace DirectX;
        const XMVECTOR w = Load(rest.parent_world_rotation);
        // L を先に当て、W、N、W⁻¹ の順（= 列ベクトルの W⁻¹ · N · W · L）。
        XMVECTOR result = XMQuaternionMultiply(Load(rest.local_rotation), w);
        result = XMQuaternionMultiply(result, Load(normalized));
        result = XMQuaternionMultiply(result, XMQuaternionInverse(w));
        return Store(result);
    }

    Float3 RetargetHipsTranslation(const Float3& vrma_translation, float hips_scale)
    {
        return {vrma_translation.x * hips_scale, vrma_translation.y * hips_scale, vrma_translation.z * hips_scale};
    }
}
