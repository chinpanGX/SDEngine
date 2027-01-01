#include "pch.h"
#include "Scene/Animation/AnimatorMotionPose.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

#include "Scene/Animation/ClipSampler.h"
#include "Scene/Animation/HumanoidRetarget.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr float MIN_ROTATION_LENGTH = 1e-6f;

        // クリップ 1 つの姿勢と、基準の姿勢との差。
        void MakeClipDelta(AnimatorControllerPlayback& playback, size_t motion, double time, std::span<BonePose> out)
        {
            MakeClipPose(playback, motion, time, out);
            const AnimatorControllerPlayback::Motion& source = playback.motions[motion];
            MakePoseDelta(source.reference_pose, out, out);
            for (size_t i = 0; i < out.size(); ++i)
            {
                // 始めの姿勢どうしの差は、丸めの誤差で「差なし」にならない。
                if (!HasChannel(source.channels[i], PoseChannels::Rotation))
                {
                    out[i].rotation = {0, 0, 0, 1};
                }
                if (!HasChannel(source.channels[i], PoseChannels::Position))
                {
                    out[i].position = {};
                }
            }
        }

        double GetLeafTime(const BlendTree::Leaf& leaf, double position)
        {
            return (leaf.speed < 0.0f ? 1.0 - position : position) * leaf.length;
        }

        void MakeTreePose(AnimatorControllerPlayback& playback, std::span<const BlendTree::Leaf> leaves,
                          double position, std::span<BonePose> out)
        {
            float weight_sum = 0.0f;
            BeginPoseSum(out);
            for (const BlendTree::Leaf& leaf : leaves)
            {
                if (leaf.weight <= 0.0f)
                {
                    continue;
                }
                MakeClipPose(playback, leaf.motion, GetLeafTime(leaf, position), playback.leaf_pose);
                AddPose(playback.leaf_pose, leaf.weight, out);
                weight_sum += leaf.weight;
            }
            FinishPoseSum(playback.start_pose, weight_sum, out);
        }

        // ボーンの成分ごとに、その成分を持つ葉だけで割り直す。持たない葉を「差なし」として混ぜると、差が薄まる。
        void MakeTreeDelta(AnimatorControllerPlayback& playback, std::span<const BlendTree::Leaf> leaves,
                           double position, std::span<BonePose> out)
        {
            BeginPoseSum(out);
            for (const BlendTree::Leaf& leaf : leaves)
            {
                if (leaf.weight <= 0.0f)
                {
                    continue;
                }
                MakeClipDelta(playback, leaf.motion, GetLeafTime(leaf, position), playback.leaf_pose);
                const std::vector<PoseChannels>& channels = playback.motions[leaf.motion].channels;
                for (size_t i = 0; i < out.size(); ++i)
                {
                    if (!HasChannel(channels[i], PoseChannels::Rotation))
                    {
                        playback.leaf_pose[i].rotation = {0, 0, 0, 0};
                    }
                }
                AddPose(playback.leaf_pose, leaf.weight, out);
            }
            for (size_t i = 0; i < out.size(); ++i)
            {
                float position_weight = 0.0f;
                for (const BlendTree::Leaf& leaf : leaves)
                {
                    if (leaf.weight > 0.0f &&
                        HasChannel(playback.motions[leaf.motion].channels[i], PoseChannels::Position))
                    {
                        position_weight += leaf.weight;
                    }
                }
                Float3& p = out[i].position;
                if (position_weight > 0.0f)
                {
                    p = {p.x / position_weight, p.y / position_weight, p.z / position_weight};
                }
                Float4& r = out[i].rotation;
                const float length = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z + r.w * r.w);
                r = length < MIN_ROTATION_LENGTH ? Float4{0, 0, 0, 1}
                                                 : Float4{r.x / length, r.y / length, r.z / length, r.w / length};
            }
        }
    }

    void MakeClipPose(AnimatorControllerPlayback& playback, size_t motion, double time, std::span<BonePose> out)
    {
        const AnimatorControllerPlayback::Motion& source = playback.motions[motion];
        SampleClip(*source.clip, time, playback.samples);
        for (size_t i = 0; i < out.size(); ++i)
        {
            out[i] = playback.start_pose[i];
            const int32_t track = source.tracks[i];
            if (track < 0)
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
                out[i].position = RetargetHipsTranslation(sample.translation, source.hips_scale);
            }
        }
    }

    bool MakeMotionPose(AnimatorControllerPlayback& playback, size_t first_motion, const AnimatorStateMachine& machine,
                        std::span<const BlendTree> trees, const AnimatorStatePlayback& state, bool is_additive,
                        std::span<BonePose> out, std::span<PoseChannels> channels)
    {
        if (state.state < 0 || static_cast<size_t>(state.state) >= trees.size())
        {
            return false;
        }
        const std::span<const BlendTree::Leaf> leaves = trees[static_cast<size_t>(state.state)].GetLeaves();
        if (leaves.empty())
        {
            const size_t motion = first_motion + static_cast<size_t>(state.state);
            if (playback.motions[motion].clip == nullptr)
            {
                return false;
            }
            (is_additive ? MakeClipDelta : MakeClipPose)(playback, motion, machine.GetClipTime(state), out);
            if (!channels.empty())
            {
                std::ranges::copy(playback.motions[motion].channels, channels.begin());
            }
            return true;
        }
        // 長さの違うクリップの足をそろえるため、秒ではなく、1 周の中の割合で読む。
        (is_additive ? MakeTreeDelta : MakeTreePose)(playback, leaves, machine.GetCyclePosition(state), out);
        std::ranges::fill(channels, PoseChannels::None);
        for (const BlendTree::Leaf& leaf : leaves)
        {
            const std::vector<PoseChannels>& added = playback.motions[leaf.motion].channels;
            for (size_t i = 0; i < channels.size() && leaf.weight > 0.0f; ++i)
            {
                channels[i] = channels[i] | added[i];
            }
        }
        return true;
    }

    void UpdateBlendTrees(std::span<BlendTree> trees, AnimatorStateMachine& machine)
    {
        for (size_t i = 0; i < trees.size(); ++i)
        {
            BlendTree& tree = trees[i];
            if (!tree.GetLeaves().empty())
            {
                tree.Evaluate(std::as_const(machine).GetParameters());
                machine.SetCycleLength(static_cast<int32_t>(i), tree.GetCycleLength());
            }
        }
    }
}
