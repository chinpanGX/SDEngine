#pragma once

#include <cstddef>
#include <span>

#include "Scene/Animation/AnimatorControllerPlayback.h"
#include "Scene/Animation/AnimatorStateMachine.h"
#include "Scene/Animation/BlendTree.h"
#include "Scene/Animation/PoseBlend.h"

// Motion 1 つの姿勢。Base Layer と上のレイヤーが使う。どれも確保しない。
namespace SDEngine::Scene
{
    // クリップ 1 つの、time 秒の姿勢。motion は playback.motions の添字で、クリップがあること。playback.samples
    // を使う。 クリップに無いボーンと、無い成分は、始めの姿勢。
    void MakeClipPose(AnimatorControllerPlayback& playback, size_t motion, double time, std::span<BonePose> out);

    // 状態 1 つの姿勢を out に、値を持つ成分を channels に作る。playback.leaf_pose を使う。
    // 状態が -1 か、Motion が空か、クリップを 1 つも読めないなら、何も書かずに偽を返す。
    // first_motion、machine、trees は、そのレイヤーのもの。trees の並びは状態と同じ。
    // is_additive が真なら、out は基準の姿勢との差。値の無い成分は、差なし（回転は (0, 0, 0, 1)、位置は 0）。
    // channels が空の span なら、成分を書かない。
    [[nodiscard]] bool MakeMotionPose(AnimatorControllerPlayback& playback, size_t first_motion,
                                      const AnimatorStateMachine& machine, std::span<const BlendTree> trees,
                                      const AnimatorStatePlayback& state, bool is_additive, std::span<BonePose> out,
                                      std::span<PoseChannels> channels);

    // 葉のある木の重みを計算し直し、1 周の長さを machine に渡す。machine を進める前に呼ぶ。trees の並びは状態と同じ。
    void UpdateBlendTrees(std::span<BlendTree> trees, AnimatorStateMachine& machine);
}
