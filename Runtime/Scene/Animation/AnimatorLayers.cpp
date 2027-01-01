#include "pch.h"
#include "Scene/Animation/AnimatorLayers.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

#include "Asset/AnimatorControllerFile.h"
#include "Scene/Animation/AnimationProvider.h"
#include "Scene/Animation/AnimatorControllerPlayback.h"
#include "Scene/Animation/AnimatorMotionPose.h"

namespace SDEngine::Scene
{
    namespace
    {
        void MakeReferencePose(AnimatorControllerPlayback& playback, size_t motion)
        {
            if (playback.motions[motion].clip == nullptr)
            {
                return;
            }
            std::vector<BonePose>& reference = playback.motions[motion].reference_pose;
            reference.assign(playback.targets.size(), BonePose{});
            MakeClipPose(playback, motion, 0.0, reference);
        }

        // 引いた Mask が前と違うときだけ、ボーンごとの値を作り直す。
        void UpdateMask(const AnimatorControllerPlayback& playback, std::shared_ptr<const Asset::AvatarMaskData> found,
                        std::shared_ptr<const Asset::AvatarMaskData>& mask, std::span<uint8_t> is_included)
        {
            if (found == mask)
            {
                return;
            }
            mask = std::move(found);
            for (size_t i = 0; i < is_included.size(); ++i)
            {
                const std::optional<Asset::AvatarMaskPart> part =
                    Asset::FindAvatarMaskPart(playback.rest_pose->bones[playback.targets[i].rest].bone);
                is_included[i] = mask == nullptr || !part || mask->parts[static_cast<size_t>(*part)] ? 1 : 0;
            }
        }

        // 差では、片方だけにある成分を、混ぜずにそのまま使う。「差なし」と混ぜると薄まる。
        void KeepSingleChannels(std::span<const BonePose> from, std::span<const PoseChannels> from_channels,
                                std::span<const BonePose> to, std::span<const PoseChannels> to_channels,
                                std::span<BonePose> out)
        {
            for (size_t i = 0; i < out.size(); ++i)
            {
                if (HasChannel(from_channels[i], PoseChannels::Rotation) !=
                    HasChannel(to_channels[i], PoseChannels::Rotation))
                {
                    out[i].rotation =
                        HasChannel(from_channels[i], PoseChannels::Rotation) ? from[i].rotation : to[i].rotation;
                }
                if (HasChannel(from_channels[i], PoseChannels::Position) !=
                    HasChannel(to_channels[i], PoseChannels::Position))
                {
                    out[i].position =
                        HasChannel(from_channels[i], PoseChannels::Position) ? from[i].position : to[i].position;
                }
            }
        }

        // layer の pose、channels、strength を、machine の今の状態から作る。
        void UpdateLayerPose(AnimatorControllerPlayback& playback, AnimatorLayerPlayback& layer, bool is_additive)
        {
            const AnimatorStateMachineOutput& output = layer.machine.GetOutput();
            if (output.should_hold_pose)
            {
                // 止めるのは、進める前の姿勢。
                layer.held_pose = layer.pose;
                layer.held_channels = layer.channels;
                layer.held_strength = layer.strength;
            }
            const auto make_pose = [&](const AnimatorStatePlayback& state, std::span<BonePose> out,
                                       std::span<PoseChannels> channels) {
                return MakeMotionPose(playback, layer.first_motion, layer.machine, layer.blend_trees, state,
                                      is_additive, out, channels);
            };
            if (!output.next)
            {
                layer.strength = make_pose(output.current, layer.pose, layer.channels) ? 1.0f : 0.0f;
                return;
            }

            // from_pose と to_pose は、Base Layer が使い終わっている。
            std::span<const BonePose> from = playback.from_pose;
            std::span<const PoseChannels> from_channels = playback.from_channels;
            float from_strength = 0.0f;
            if (output.blends_from_held_pose)
            {
                from = layer.held_pose;
                from_channels = layer.held_channels;
                from_strength = layer.held_strength;
            }
            else if (make_pose(output.current, playback.from_pose, playback.from_channels))
            {
                from_strength = 1.0f;
            }
            const float t = output.weight;
            // 割合 0 の行き先は、行き先だけにあるボーンも効かない。
            const bool has_to = t > 0.0f && make_pose(*output.next, playback.to_pose, playback.to_channels);
            if (from_strength > 0.0f && has_to)
            {
                BlendPoses(from, playback.to_pose, t, layer.pose);
                if (is_additive)
                {
                    KeepSingleChannels(from, from_channels, playback.to_pose, playback.to_channels, layer.pose);
                }
                std::ranges::transform(from_channels, playback.to_channels, layer.channels.begin(),
                                       [](PoseChannels a, PoseChannels b) { return a | b; });
                layer.strength = from_strength + (1.0f - from_strength) * t;
            }
            else if (from_strength > 0.0f)
            {
                std::ranges::copy(from, layer.pose.begin());
                std::ranges::copy(from_channels, layer.channels.begin());
                layer.strength = from_strength * (1.0f - t);
            }
            else
            {
                if (has_to)
                {
                    layer.pose = playback.to_pose;
                    layer.channels = playback.to_channels;
                }
                layer.strength = has_to ? t : 0.0f;
            }
        }

        float ToUsableWeight(float weight, bool is_additive)
        {
            if (!std::isfinite(weight))
            {
                return 0.0f;
            }
            return is_additive ? std::max(weight, 0.0f) : std::clamp(weight, 0.0f, 1.0f);
        }
    }

    void BindLayers(AnimatorControllerPlayback& playback)
    {
        const size_t count = playback.targets.size();
        playback.base_mask = nullptr;
        playback.base_is_included.assign(count, 1);
        playback.layered_pose = playback.start_pose;
        playback.from_channels.assign(count, PoseChannels::None);
        playback.to_channels.assign(count, PoseChannels::None);
        playback.masked_channels.assign(count, PoseChannels::None);
        for (size_t i = 0; i < playback.upper_layers.size(); ++i)
        {
            AnimatorLayerPlayback& layer = playback.upper_layers[i];
            layer.mask = nullptr;
            layer.is_included.assign(count, 1);
            layer.pose = playback.start_pose;
            layer.held_pose = playback.start_pose;
            layer.channels.assign(count, PoseChannels::None);
            layer.held_channels.assign(count, PoseChannels::None);
            layer.strength = 0.0f;
            layer.held_strength = 0.0f;
            if (playback.controller->upper_layers[i].blending != Asset::AnimatorLayerBlending::Additive ||
                playback.rest_pose == nullptr)
            {
                continue;
            }
            for (size_t state = 0; state < layer.blend_trees.size(); ++state)
            {
                MakeReferencePose(playback, layer.first_motion + state);
                for (const BlendTree::Leaf& leaf : layer.blend_trees[state].GetLeaves())
                {
                    MakeReferencePose(playback, leaf.motion);
                }
            }
        }
    }

    void RestartLayers(std::span<AnimatorLayerPlayback> layers)
    {
        for (AnimatorLayerPlayback& layer : layers)
        {
            layer.machine.Restart();
            layer.weight = layer.initial_weight;
        }
    }

    void UpdateLayerMachines(AnimatorControllerPlayback& playback, double delta_seconds, float playback_speed)
    {
        const std::span<AnimatorParameterValue> parameters = playback.machine.GetParameters();
        // Base Layer を先に進めると、そこで下がった Trigger を、上のレイヤーが使えない。
        for (AnimatorLayerPlayback& layer : playback.upper_layers)
        {
            std::ranges::copy(parameters, layer.machine.GetParameters().begin());
        }
        UpdateBlendTrees(playback.blend_trees, playback.machine);
        for (AnimatorLayerPlayback& layer : playback.upper_layers)
        {
            UpdateBlendTrees(layer.blend_trees, layer.machine);
        }
        playback.machine.Update(delta_seconds, playback_speed);
        for (AnimatorLayerPlayback& layer : playback.upper_layers)
        {
            layer.machine.Update(delta_seconds, playback_speed);
        }
        for (size_t i = 0; i < parameters.size(); ++i)
        {
            if (playback.controller->parameters[i].type != Asset::AnimatorParameterType::Trigger)
            {
                continue;
            }
            for (const AnimatorLayerPlayback& layer : playback.upper_layers)
            {
                parameters[i].bool_value = parameters[i].bool_value && layer.machine.GetParameters()[i].bool_value;
            }
        }
    }

    void ApplyLayers(AnimatorControllerPlayback& playback, IAnimationProvider& provider)
    {
        const Asset::AnimatorControllerDesc& controller = *playback.controller;
        UpdateMask(playback, provider.FindMask(controller.base_mask), playback.base_mask, playback.base_is_included);
        playback.layered_pose = playback.output_pose;
        for (size_t i = 0; i < playback.layered_pose.size(); ++i)
        {
            if (playback.base_is_included[i] == 0)
            {
                playback.layered_pose[i] = playback.start_pose[i];
            }
        }
        for (size_t i = 0; i < playback.upper_layers.size(); ++i)
        {
            AnimatorLayerPlayback& layer = playback.upper_layers[i];
            const Asset::AnimatorLayerDesc& desc = controller.upper_layers[i];
            const bool is_additive = desc.blending == Asset::AnimatorLayerBlending::Additive;
            UpdateMask(playback, provider.FindMask(desc.mask), layer.mask, layer.is_included);
            // 重みが 0 でも作る。遷移の途中で重みを上げたときに、止めた姿勢が要るため。
            UpdateLayerPose(playback, layer, is_additive);
            const float strength = layer.strength * ToUsableWeight(layer.weight, is_additive);
            if (strength <= 0.0f)
            {
                continue;
            }
            for (size_t bone = 0; bone < layer.channels.size(); ++bone)
            {
                playback.masked_channels[bone] =
                    layer.is_included[bone] != 0 ? layer.channels[bone] : PoseChannels::None;
            }
            (is_additive ? ApplyAdditiveLayer : ApplyOverrideLayer)(layer.pose, playback.masked_channels, strength,
                                                                    playback.layered_pose);
        }
    }
}
