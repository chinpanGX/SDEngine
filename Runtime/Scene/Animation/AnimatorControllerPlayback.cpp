#include "pch.h"
#include "Scene/Animation/AnimatorControllerPlayback.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <span>
#include <utility>

#include "Core/Hash64.h"
#include "Core/Log.h"
#include "Scene/Animation/AnimationProvider.h"
#include "Scene/Animation/AnimatorBones.h"
#include "Scene/Animation/VrmConstraint.h"
#include "Scene/ComponentRegistration.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Transform.h"

namespace SDEngine::Scene
{
    // 保存と digest の対象外。
    SDENGINE_RUNTIME_ONLY_COMPONENT(AnimatorControllerPlayback, ClassId::Script)

    namespace
    {
        constexpr int32_t NO_TRACK = -1;

        int32_t FindTrack(const Asset::AnimationClip& clip, const Asset::HumanoidBoneName& bone)
        {
            for (size_t t = 0; t < clip.tracks.size(); ++t)
            {
                if (clip.tracks[t].bone == bone)
                {
                    return static_cast<int32_t>(t);
                }
            }
            return NO_TRACK;
        }

        // 新しいクリップにトラックがあるボーンを、targets に足す。前の targets は残す。
        // 新しい動きに無いボーンを、始めの姿勢に戻すため。
        void AddTargets(Scene& scene, Entity entity, IAnimationProvider& provider, AnimatorControllerPlayback& playback)
        {
            std::vector<AnimatorBone> bones;
            CollectAnimatorBones(scene, entity, bones);
            const HumanoidRestPose* rest = bones.empty() ? nullptr : provider.FindRestPose(bones.front().reference.vrm);
            if (rest != playback.rest_pose)
            {
                // 添字は、前のモデルのもの。
                playback.targets.clear();
                playback.start_pose.clear();
            }
            playback.rest_pose = rest;
            playback.constraint_targets.clear();
            if (rest == nullptr)
            {
                return;
            }
            const AssetRef vrm = bones.front().reference.vrm;
            BindVrmConstraints(bones, vrm, rest->constraints, playback.constraint_targets);
            for (const AnimatorBone& bone : bones)
            {
                if (!(bone.reference.vrm == vrm) || bone.reference.node_index < 0)
                {
                    continue;
                }
                const auto found = std::ranges::find(rest->bones, static_cast<uint32_t>(bone.reference.node_index),
                                                     &HumanoidBoneRest::node);
                if (found == rest->bones.end())
                {
                    continue;
                }
                bool has_track = false;
                bool has_translation = false;
                for (const AnimatorControllerPlayback::Motion& motion : playback.motions)
                {
                    const int32_t track = motion.clip == nullptr ? NO_TRACK : FindTrack(*motion.clip, found->bone);
                    if (track == NO_TRACK)
                    {
                        continue;
                    }
                    has_track = true;
                    has_translation |= !motion.clip->tracks[static_cast<size_t>(track)].translation_keys.empty();
                }
                if (!has_track)
                {
                    continue;
                }
                auto target =
                    std::ranges::find(playback.targets, bone.entity, &AnimatorControllerPlayback::Target::entity);
                if (target == playback.targets.end())
                {
                    const std::optional<Entity> bone_entity = scene.FindEntity(bone.entity);
                    if (!bone_entity || !bone_entity->Has<Transform>())
                    {
                        continue;
                    }
                    const Transform& transform = bone_entity->Read<Transform>();
                    const auto& r = transform.local_rotation;
                    const auto& p = transform.local_position;
                    playback.start_pose.push_back({{r.x, r.y, r.z, r.w}, {p.x, p.y, p.z}});
                    playback.targets.push_back(
                        {bone.entity, static_cast<uint32_t>(found - rest->bones.begin()), false});
                    target = playback.targets.end() - 1;
                }
                target->writes_position |= found->bone == "hips" && has_translation;
            }
        }

        // 木の値に合わせて、状態の 1 周の長さを替える。machine を進める前に呼ぶ。
        void UpdateBlendTrees(AnimatorControllerPlayback& playback)
        {
            for (size_t i = 0; i < playback.blend_trees.size(); ++i)
            {
                BlendTree& tree = playback.blend_trees[i];
                if (!tree.GetLeaves().empty())
                {
                    tree.Evaluate(std::as_const(playback.machine).GetParameters());
                    playback.machine.SetCycleLength(static_cast<int32_t>(i), tree.GetCycleLength());
                }
            }
        }

        void Bind(Scene& scene, Entity entity, IAnimationProvider& provider, const AssetRef& controller_ref,
                  std::shared_ptr<const Asset::AnimatorControllerDesc> controller, AnimatorControllerPlayback& playback)
        {
            std::vector<float> lengths;
            playback.motions.clear();
            playback.state_ids.clear();
            playback.parameter_ids.clear();
            for (const Asset::AnimatorParameterDesc& parameter : controller->parameters)
            {
                playback.parameter_ids.push_back(Hash64(parameter.name));
            }
            for (const Asset::AnimatorStateDesc& state : controller->states)
            {
                AnimatorControllerPlayback::Motion motion;
                if (!(state.motion == AssetRef{}))
                {
                    motion.clip = provider.FindClip(state.motion);
                }
                lengths.push_back(motion.clip == nullptr ? 0.0f : motion.clip->GetLength());
                playback.motions.push_back(std::move(motion));
                playback.state_ids.push_back(Hash64(state.name));
            }
            const auto add_leaf_motion = [&](const AssetRef& ref) -> std::optional<BlendTree::Clip> {
                const Asset::AnimationClip* clip = provider.FindClip(ref);
                if (clip == nullptr)
                {
                    return std::nullopt;
                }
                playback.motions.push_back({.clip = clip});
                return BlendTree::Clip{.motion = static_cast<uint32_t>(playback.motions.size() - 1),
                                       .length = clip->GetLength()};
            };
            playback.blend_trees.assign(controller->states.size(), BlendTree{});
            for (size_t i = 0; i < controller->states.size(); ++i)
            {
                playback.blend_trees[i].Build(controller->blend_trees, controller->states[i].blend_tree,
                                              add_leaf_motion);
            }
            playback.machine.Reset(controller, lengths);
            UpdateBlendTrees(playback);
            AddTargets(scene, entity, provider, playback);

            size_t sample_count = 0;
            for (AnimatorControllerPlayback::Motion& motion : playback.motions)
            {
                if (motion.clip == nullptr || playback.rest_pose == nullptr)
                {
                    continue;
                }
                sample_count = std::max(sample_count, motion.clip->tracks.size());
                motion.hips_scale = ComputeHipsScale(*playback.rest_pose, *motion.clip);
                for (const AnimatorControllerPlayback::Target& target : playback.targets)
                {
                    motion.tracks.push_back(FindTrack(*motion.clip, playback.rest_pose->bones[target.rest].bone));
                }
            }
            playback.samples.assign(sample_count, SampledTrackPose{});
            const size_t count = playback.targets.size();
            playback.held_pose.assign(count, BonePose{});
            playback.from_pose.assign(count, BonePose{});
            playback.to_pose.assign(count, BonePose{});
            playback.leaf_pose.assign(count, BonePose{});
            // 1 回も姿勢を書かないうちに止めた姿勢へ写しても、始めの姿勢になるようにする。
            playback.output_pose = playback.start_pose;
            playback.controller_ref = controller_ref;
            playback.controller = std::move(controller);
            playback.provider = &provider;
        }

        // time 秒のクリップの姿勢を out に作る。motion のクリップは空でないこと。
        void MakeClipPose(AnimatorControllerPlayback& playback, const AnimatorControllerPlayback::Motion& motion,
                          double time, std::span<BonePose> out)
        {
            SampleClip(*motion.clip, time, playback.samples);
            for (size_t i = 0; i < out.size(); ++i)
            {
                // クリップに無いボーンと、無い成分は、始めの姿勢。
                out[i] = playback.start_pose[i];
                const int32_t track = motion.tracks[i];
                if (track == NO_TRACK)
                {
                    continue;
                }
                const AnimatorControllerPlayback::Target& target = playback.targets[i];
                const SampledTrackPose& sample = playback.samples[static_cast<size_t>(track)];
                if (sample.has_rotation)
                {
                    out[i].rotation = RetargetRotation(playback.rest_pose->bones[target.rest], sample.rotation);
                }
                if (target.writes_position && sample.has_translation)
                {
                    out[i].position = RetargetHipsTranslation(sample.translation, motion.hips_scale);
                }
            }
        }

        // 状態の姿勢を out に作る。Motion が空か、クリップを 1 つも読めない状態では、何もせずに偽を返す。
        bool MakeStatePose(AnimatorControllerPlayback& playback, const AnimatorStatePlayback& state,
                           std::span<BonePose> out)
        {
            if (state.state < 0 || static_cast<size_t>(state.state) >= playback.blend_trees.size())
            {
                return false;
            }
            const std::span<const BlendTree::Leaf> leaves =
                playback.blend_trees[static_cast<size_t>(state.state)].GetLeaves();
            if (leaves.empty())
            {
                const AnimatorControllerPlayback::Motion& motion = playback.motions[static_cast<size_t>(state.state)];
                if (motion.clip == nullptr)
                {
                    return false;
                }
                MakeClipPose(playback, motion, playback.machine.GetClipTime(state), out);
                return true;
            }
            // 長さの違うクリップの足をそろえるため、秒ではなく、1 周の中の割合で読む。
            const double position = playback.machine.GetCyclePosition(state);
            float weight_sum = 0.0f;
            BeginPoseSum(out);
            for (const BlendTree::Leaf& leaf : leaves)
            {
                if (leaf.weight <= 0.0f)
                {
                    continue;
                }
                const double leaf_position = leaf.speed < 0.0f ? 1.0 - position : position;
                MakeClipPose(playback, playback.motions[leaf.motion], leaf_position * leaf.length, playback.leaf_pose);
                AddPose(playback.leaf_pose, leaf.weight, out);
                weight_sum += leaf.weight;
            }
            FinishPoseSum(playback.start_pose, weight_sum, out);
            return true;
        }

        void UpdateOutputPose(AnimatorControllerPlayback& playback, const AnimatorStateMachineOutput& output)
        {
            if (output.should_hold_pose)
            {
                // 止めるのは、進める前の姿勢。ここでの output_pose は、前の更新で出したもの。
                playback.held_pose = playback.output_pose;
            }
            if (!output.next)
            {
                // 遷移が終わった更新では、Motion が空の状態でも前の姿勢を 1 回だけ残す。
                if (!MakeStatePose(playback, output.current, playback.output_pose) && !output.has_finished_transition)
                {
                    playback.output_pose = playback.start_pose;
                }
                return;
            }
            const bool has_from =
                output.blends_from_held_pose || MakeStatePose(playback, output.current, playback.from_pose);
            const std::span<const BonePose> from =
                output.blends_from_held_pose ? std::span<const BonePose>(playback.held_pose) : playback.from_pose;
            const bool has_to = MakeStatePose(playback, *output.next, playback.to_pose);
            if (has_from && has_to)
            {
                BlendPoses(from, playback.to_pose, output.weight, playback.output_pose);
            }
            else if (has_from)
            {
                // Motion が空の側とは混ぜない。もう片方の姿勢だけを出す。
                std::ranges::copy(from, playback.output_pose.begin());
            }
            else
            {
                playback.output_pose = has_to ? playback.to_pose : playback.start_pose;
            }
        }

        void WritePose(Scene& scene, const AnimatorControllerPlayback& playback)
        {
            for (size_t i = 0; i < playback.targets.size(); ++i)
            {
                const AnimatorControllerPlayback::Target& target = playback.targets[i];
                const std::optional<Entity> bone = scene.FindEntity(target.entity);
                if (!bone || !bone->Has<Transform>())
                {
                    continue;
                }
                const BonePose& pose = playback.output_pose[i];
                Transform& transform = bone->Get<Transform>();
                transform.local_rotation = {pose.rotation.x, pose.rotation.y, pose.rotation.z, pose.rotation.w};
                if (target.writes_position)
                {
                    transform.local_position = {pose.position.x, pose.position.y, pose.position.z};
                }
            }
        }
    }

    void EnsureControllerPlayback(Scene& scene)
    {
        // ForEach の中では足せないので、先に集める。
        thread_local std::vector<Guid> missing;
        missing.clear();
        scene.ForEach<Animator>([&](Entity entity) {
            if (!(entity.Read<Animator>().controller == AssetRef{}) && !entity.Has<AnimatorControllerPlayback>())
            {
                missing.push_back(entity.GetGuid());
            }
        });
        for (const Guid& guid : missing)
        {
            if (const std::optional<Entity> entity = scene.FindEntity(guid))
            {
                entity->Add(AnimatorControllerPlayback{});
            }
        }
    }

    bool BindControllerPlayback(Scene& scene, Entity entity, const Animator& animator,
                                AnimatorControllerPlayback& playback)
    {
        IAnimationProvider* provider = GetAnimationProvider();
        std::shared_ptr<const Asset::AnimatorControllerDesc> controller =
            provider == nullptr ? nullptr : provider->FindController(animator.controller);
        if (controller == nullptr || controller->states.empty())
        {
            // 姿勢にも状態にも触らない。覚えている値だけを替え、読める Controller に戻ったら初めから動かす。
            playback.controller_ref = animator.controller;
            playback.controller = std::move(controller);
            playback.provider = provider;
            return false;
        }
        if (!(playback.controller_ref == animator.controller) || playback.controller != controller ||
            playback.provider != provider)
        {
            Bind(scene, entity, *provider, animator.controller, std::move(controller), playback);
        }
        return true;
    }

    void UpdateControllerPlayback(Scene& scene, Entity entity, const Animator& animator,
                                  AnimatorControllerPlayback& playback, double delta_seconds)
    {
        if (!IsActiveInHierarchy(scene, entity))
        {
            // 戻すのは、有効に戻った更新ではなく、無効と分かった更新。
            // 有効に戻したフレームにスクリプトが書いたパラメータを、消さないため。
            playback.machine.Restart();
            return;
        }
        playback.has_been_active = true;
        if (!animator.enabled)
        {
            return;
        }
        if (!BindControllerPlayback(scene, entity, animator, playback))
        {
            return;
        }
        float speed = animator.speed;
        if (speed < 0.0f)
        {
            if (!playback.has_warned_negative_speed)
            {
                playback.has_warned_negative_speed = true;
                LogWarning("Animation", "Animator: a negative speed is treated as 0 while a controller is set");
            }
            speed = 0.0f;
        }
        else
        {
            playback.has_warned_negative_speed = false;
        }
        UpdateBlendTrees(playback);
        const AnimatorStateMachineOutput& output = playback.machine.Update(delta_seconds, speed);
        // ボーンか VRM が無くても、状態は進める。
        if (playback.rest_pose == nullptr || playback.targets.empty())
        {
            return;
        }
        UpdateOutputPose(playback, output);
        WritePose(scene, playback);
        ApplyVrmConstraints(scene, entity, playback.rest_pose->constraints, playback.constraint_targets);
    }
}
