#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "Asset/AnimatorControllerFile.h"
#include "Asset/Vrm/AnimationClip.h"
#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"
#include "Scene/Animation/AnimatorLayers.h"
#include "Scene/Animation/AnimatorStateMachine.h"
#include "Scene/Animation/BlendTree.h"
#include "Scene/Animation/ClipSampler.h"
#include "Scene/Animation/HumanoidRetarget.h"
#include "Scene/Animation/PoseBlend.h"
#include "Scene/Animation/VrmConstraint.h"
#include "Scene/Animator.h"
#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    // Controller で動く Animator の実行中の値。保存と digest の対象外。
    struct AnimatorControllerPlayback
    {
        // 動かすボーン 1 つ。
        struct Target
        {
            Guid entity;
            // HumanoidRestPose::bones の添字。
            uint32_t rest = 0;
            // 腰で、どれかのクリップに移動がある。1 回真になったら、Controller を替えても真のまま。
            bool writes_position = false;
        };

        // 1 つのクリップの動き。
        struct Motion
        {
            // Motion が空か、読めなければ nullptr。
            const Asset::AnimationClip* clip = nullptr;
            float hips_scale = 1.0f;
            // targets と同じ並び。クリップに無いボーンは -1。
            std::vector<int32_t> tracks;
            // targets と同じ並び。クリップが値を持つ成分。クリップが無ければ空。
            std::vector<PoseChannels> channels;
            // targets と同じ並び。クリップの時刻 0 の姿勢。Additive のレイヤーが使うクリップだけで、ほかは空。
            std::vector<BonePose> reference_pose;
        };

        // 結び付けた時点の入力。どれかが変わったら結び直す。
        AssetRef controller_ref;
        std::shared_ptr<const Asset::AnimatorControllerDesc> controller;
        const void* provider = nullptr;
        // 名前の Hash64 の値。並びは、controller の parameters と states と同じ。
        // state_ids、machine、blend_trees は Base Layer のもの。パラメータの値は、machine が正とする値を持つ。
        std::vector<uint64_t> parameter_ids;
        std::vector<uint64_t> state_ids;

        AnimatorStateMachine machine;
        const HumanoidRestPose* rest_pose = nullptr;
        std::vector<Target> targets;
        std::vector<VrmConstraintTarget> constraint_targets;
        // Base Layer の状態、上のレイヤーの状態（番号の順）、全部の木の葉の順。木の状態では、クリップが空。
        std::vector<Motion> motions;
        // states と同じ並び。クリップの状態では、葉が 0 個。
        std::vector<BlendTree> blend_trees;
        // upper_layers[i] が、レイヤー i + 1。
        std::vector<AnimatorLayerPlayback> upper_layers;
        std::shared_ptr<const Asset::AvatarMaskData> base_mask;
        // 次の 6 つは targets と同じ並び。毎フレーム使い回す（確保しない）。
        // start_pose は、ボーンが初めて targets に入ったときの Transform の値。Controller を替えても取り直さない。
        std::vector<BonePose> start_pose;
        std::vector<BonePose> held_pose;
        // Base Layer だけの姿勢。次の更新で止めた姿勢の元になるので、上のレイヤーを混ぜない。
        std::vector<BonePose> output_pose;
        std::vector<BonePose> from_pose;
        std::vector<BonePose> to_pose;
        // 木の葉 1 つの姿勢。
        std::vector<BonePose> leaf_pose;
        // 次の 5 つも targets と同じ並び。毎フレーム使い回す（確保しない）。
        // Mask で動かすボーンは 1。
        std::vector<uint8_t> base_is_included;
        // 全部のレイヤーを重ねた、ボーンに書く姿勢。
        std::vector<BonePose> layered_pose;
        std::vector<PoseChannels> from_channels;
        std::vector<PoseChannels> to_channels;
        // Mask で外したボーンを None にした成分。
        std::vector<PoseChannels> masked_channels;
        // いちばん多いクリップのトラックの数。
        std::vector<SampledTrackPose> samples;
        bool has_warned_negative_speed = false;
        // エンティティが有効なときに、更新かスクリプトの呼び出しを 1 回でも受けた。Controller を替えても戻さない。
        bool has_been_active = false;
    };

    // どれかのレイヤーに状態がある。偽の Controller は、動かさない。
    [[nodiscard]] bool HasState(const Asset::AnimatorControllerDesc& controller);

    // Controller のある Animator に、AnimatorControllerPlayback を足す。ForEach の外で呼ぶ。
    void EnsureControllerPlayback(Scene& scene);

    // animator.controller を引き、playback が覚えているものと違えば結び付ける。同じなら何もしない。
    // 真なら、machine と upper_layers を使ってよい。偽は、Controller
    // を読めないか、どのレイヤーにも状態が無い。警告は出さない。
    [[nodiscard]] bool BindControllerPlayback(Scene& scene, Entity entity, const Animator& animator,
                                              AnimatorControllerPlayback& playback);

    // Controller のある Animator を 1 体進めて、姿勢をボーンに書く。animator.controller は空でないこと。
    // ヒープを確保するのは、Controller の参照、中身、提供の実装のどれかが変わった更新だけ。
    void UpdateControllerPlayback(Scene& scene, Entity entity, const Animator& animator,
                                  AnimatorControllerPlayback& playback, double delta_seconds);
}
