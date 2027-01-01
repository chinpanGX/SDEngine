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
#include "Scene/Animation/AnimatorLayers.h"
#include "Scene/Animation/AnimatorMotionPose.h"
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

        PoseChannels FindChannels(const Asset::BoneTrack& track, const AnimatorControllerPlayback::Target& target)
        {
            const bool has_position = target.writes_position && !track.translation_keys.empty();
            return (track.rotation_keys.empty() ? PoseChannels::None : PoseChannels::Rotation) |
                   (has_position ? PoseChannels::Position : PoseChannels::None);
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

        void Bind(Scene& scene, Entity entity, IAnimationProvider& provider, const AssetRef& controller_ref,
                  std::shared_ptr<const Asset::AnimatorControllerDesc> controller, AnimatorControllerPlayback& playback)
        {
            playback.motions.clear();
            playback.state_ids.clear();
            playback.parameter_ids.clear();
            for (const Asset::AnimatorParameterDesc& parameter : controller->parameters)
            {
                playback.parameter_ids.push_back(Hash64(parameter.name));
            }
            // 状態の Motion を motions に足して、長さを返す。
            const auto add_states = [&](std::span<const Asset::AnimatorStateDesc> states, std::vector<uint64_t>& ids) {
                std::vector<float> lengths;
                for (const Asset::AnimatorStateDesc& state : states)
                {
                    const Asset::AnimationClip* clip =
                        state.motion == AssetRef{} ? nullptr : provider.FindClip(state.motion);
                    lengths.push_back(clip == nullptr ? 0.0f : clip->GetLength());
                    playback.motions.push_back({.clip = clip});
                    ids.push_back(Hash64(state.name));
                }
                return lengths;
            };
            playback.machine.Reset(controller, add_states(controller->states, playback.state_ids));
            playback.upper_layers.clear();
            playback.upper_layers.resize(controller->upper_layers.size());
            for (size_t i = 0; i < playback.upper_layers.size(); ++i)
            {
                const Asset::AnimatorLayerDesc& desc = controller->upper_layers[i];
                AnimatorLayerPlayback& layer = playback.upper_layers[i];
                layer.first_motion = playback.motions.size();
                layer.machine.Reset(controller, add_states(desc.states, layer.state_ids), i + 1);
                layer.initial_weight = desc.weight;
                layer.weight = desc.weight;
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
            const auto build_trees = [&](std::span<const Asset::AnimatorStateDesc> states,
                                         std::vector<BlendTree>& trees, AnimatorStateMachine& machine) {
                trees.assign(states.size(), BlendTree{});
                for (size_t i = 0; i < states.size(); ++i)
                {
                    trees[i].Build(controller->blend_trees, states[i].blend_tree, add_leaf_motion);
                }
                UpdateBlendTrees(trees, machine);
            };
            build_trees(controller->states, playback.blend_trees, playback.machine);
            for (size_t i = 0; i < playback.upper_layers.size(); ++i)
            {
                AnimatorLayerPlayback& layer = playback.upper_layers[i];
                build_trees(controller->upper_layers[i].states, layer.blend_trees, layer.machine);
            }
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
                    const int32_t track = FindTrack(*motion.clip, playback.rest_pose->bones[target.rest].bone);
                    motion.tracks.push_back(track);
                    motion.channels.push_back(
                        track == NO_TRACK ? PoseChannels::None
                                          : FindChannels(motion.clip->tracks[static_cast<size_t>(track)], target));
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
            BindLayers(playback);
        }

        bool MakeBasePose(AnimatorControllerPlayback& playback, const AnimatorStatePlayback& state,
                          std::span<BonePose> out)
        {
            return MakeMotionPose(playback, 0, playback.machine, playback.blend_trees, state, false, out, {});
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
                if (!MakeBasePose(playback, output.current, playback.output_pose) && !output.has_finished_transition)
                {
                    playback.output_pose = playback.start_pose;
                }
                return;
            }
            const bool has_from =
                output.blends_from_held_pose || MakeBasePose(playback, output.current, playback.from_pose);
            const std::span<const BonePose> from =
                output.blends_from_held_pose ? std::span<const BonePose>(playback.held_pose) : playback.from_pose;
            const bool has_to = MakeBasePose(playback, *output.next, playback.to_pose);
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
                const BonePose& pose = playback.layered_pose[i];
                Transform& transform = bone->Get<Transform>();
                transform.local_rotation = {pose.rotation.x, pose.rotation.y, pose.rotation.z, pose.rotation.w};
                if (target.writes_position)
                {
                    transform.local_position = {pose.position.x, pose.position.y, pose.position.z};
                }
            }
        }

        bool HasState(const Asset::AnimatorControllerDesc& controller)
        {
            return !controller.states.empty() ||
                   std::ranges::any_of(controller.upper_layers,
                                       [](const Asset::AnimatorLayerDesc& layer) { return !layer.states.empty(); });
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
        if (controller == nullptr || !HasState(*controller))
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
            RestartLayers(playback.upper_layers);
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
        UpdateLayerMachines(playback, delta_seconds, speed);
        // ボーンか VRM が無くても、状態は進める。
        if (playback.rest_pose == nullptr || playback.targets.empty())
        {
            return;
        }
        UpdateOutputPose(playback, playback.machine.GetOutput());
        ApplyLayers(playback, *GetAnimationProvider());
        WritePose(scene, playback);
        ApplyVrmConstraints(scene, entity, playback.rest_pose->constraints, playback.constraint_targets);
    }
}
