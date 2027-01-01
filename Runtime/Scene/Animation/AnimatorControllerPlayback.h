#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "Asset/AnimatorControllerFile.h"
#include "Asset/Vrm/AnimationClip.h"
#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"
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
        };

        // 結び付けた時点の入力。どれかが変わったら結び直す。
        AssetRef controller_ref;
        std::shared_ptr<const Asset::AnimatorControllerDesc> controller;
        const void* provider = nullptr;
        // 名前の Hash64 の値。並びは、controller の parameters と states と同じ。
        std::vector<uint64_t> parameter_ids;
        std::vector<uint64_t> state_ids;

        AnimatorStateMachine machine;
        const HumanoidRestPose* rest_pose = nullptr;
        std::vector<Target> targets;
        std::vector<VrmConstraintTarget> constraint_targets;
        // 先頭は states と同じ並び（木の状態では、クリップが空）。その後ろに、木の葉のクリップが続く。
        std::vector<Motion> motions;
        // states と同じ並び。クリップの状態では、葉が 0 個。
        std::vector<BlendTree> blend_trees;
        // 次の 6 つは targets と同じ並び。毎フレーム使い回す（確保しない）。
        // start_pose は、ボーンが初めて targets に入ったときの Transform の値。Controller を替えても取り直さない。
        std::vector<BonePose> start_pose;
        std::vector<BonePose> held_pose;
        std::vector<BonePose> output_pose;
        std::vector<BonePose> from_pose;
        std::vector<BonePose> to_pose;
        // 木の葉 1 つの姿勢。
        std::vector<BonePose> leaf_pose;
        // いちばん多いクリップのトラックの数。
        std::vector<SampledTrackPose> samples;
        bool has_warned_negative_speed = false;
        // エンティティが有効なときに、更新かスクリプトの呼び出しを 1 回でも受けた。Controller を替えても戻さない。
        bool has_been_active = false;
    };

    // Controller のある Animator に、AnimatorControllerPlayback を足す。ForEach の外で呼ぶ。
    void EnsureControllerPlayback(Scene& scene);

    // animator.controller を引き、playback が覚えているものと違えば結び付ける。同じなら何もしない。
    // 真なら、machine を使ってよい。偽は、Controller を読めないか、状態が 0 個。警告は出さない。
    [[nodiscard]] bool BindControllerPlayback(Scene& scene, Entity entity, const Animator& animator,
                                              AnimatorControllerPlayback& playback);

    // Controller のある Animator を 1 体進めて、姿勢をボーンに書く。animator.controller は空でないこと。
    // ヒープを確保するのは、Controller の参照、中身、提供の実装のどれかが変わった更新だけ。
    void UpdateControllerPlayback(Scene& scene, Entity entity, const Animator& animator,
                                  AnimatorControllerPlayback& playback, double delta_seconds);
}
