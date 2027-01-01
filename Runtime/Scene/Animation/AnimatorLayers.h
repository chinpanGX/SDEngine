#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "Asset/AvatarMaskFile.h"
#include "Scene/Animation/AnimatorStateMachine.h"
#include "Scene/Animation/BlendTree.h"
#include "Scene/Animation/PoseBlend.h"

namespace SDEngine::Scene
{
    class IAnimationProvider;
    struct AnimatorControllerPlayback;

    // 上のレイヤー（2 つ目から）の実行中の値。
    struct AnimatorLayerPlayback
    {
        AnimatorStateMachine machine;
        // 名前の Hash64 の値。並びは、このレイヤーの状態と同じ。
        std::vector<uint64_t> state_ids;
        // AnimatorControllerPlayback::motions の中の、このレイヤーの 1 つ目の状態。
        size_t first_motion = 0;
        // 並びは、このレイヤーの状態と同じ。
        std::vector<BlendTree> blend_trees;
        // ファイルの値。
        float initial_weight = 0.0f;
        // 書かれたままの値。使うときに収める。
        float weight = 0.0f;
        std::shared_ptr<const Asset::AvatarMaskData> mask;
        // 次の 5 つは targets と同じ並び。毎フレーム使い回す（確保しない）。
        // Mask で動かすボーンは 1。
        std::vector<uint8_t> is_included;
        // Additive のレイヤーでは、基準の姿勢との差。
        std::vector<BonePose> pose;
        std::vector<BonePose> held_pose;
        std::vector<PoseChannels> channels;
        std::vector<PoseChannels> held_channels;
        // Motion が空の状態との間の遷移で変わる、効く強さ（0〜1）。レイヤーの重みは掛けない。
        float strength = 0.0f;
        float held_strength = 0.0f;
    };

    // 次の 4 つは、BindLayers のほかは確保しない。

    // 上のレイヤーと Base Layer の、targets と同じ並びのものを作る。playback のほかの値を結び付けたあとに呼ぶ。
    // Mask は空にする。次の ApplyLayers が、引いた Mask で埋める。
    void BindLayers(AnimatorControllerPlayback& playback);
    // 状態を初めに、重みをファイルの値に戻す。Controller を読めないあいだも呼ばれるので、Controller は見ない。
    void RestartLayers(std::span<AnimatorLayerPlayback> layers);
    // Base Layer と上の全部のレイヤーの状態を進める。結果は、それぞれの machine.GetOutput() で読む。
    // Trigger は、この更新では全部のレイヤーが使える。1 つでも使えば、終わりに下がる。
    void UpdateLayerMachines(AnimatorControllerPlayback& playback, double delta_seconds, float playback_speed);
    // playback.output_pose に上のレイヤーを重ねて、playback.layered_pose に作る。
    void ApplyLayers(AnimatorControllerPlayback& playback, IAnimationProvider& provider);
}
