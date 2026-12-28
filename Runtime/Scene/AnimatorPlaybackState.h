#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "Asset/Vrm/AnimationClip.h"
#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"
#include "Scene/Animation/ClipSampler.h"
#include "Scene/Animation/HumanoidRetarget.h"
#include "Scene/Animation/VrmConstraint.h"

namespace SDEngine::Scene
{
    // Animator の実行中の値。保存と digest の対象外（AnimatorSystem が最初に動いたとき足す）。
    struct AnimatorPlaybackState
    {
        // 動かすボーン 1 つ。
        struct Target
        {
            Guid entity;
            // HumanoidRestPose::bones の添字。
            uint32_t rest = 0;
            // クリップの tracks の添字。
            uint32_t track = 0;
            bool is_hips = false;
        };

        // 再生位置（秒。ループで巻き戻さない累計。サンプルするときに WrapClipTime をかける）。
        double position = 0.0;

        // 前の更新で再生したクリップの番号。-1 はまだ再生していない。
        int32_t played_clip = -1;
        // 警告を出した無効な Current Clip の値。同じ値のあいだは警告を繰り返さない。
        std::optional<int32_t> warned_clip;

        // 結び付けた時点の入力。変わったら結び直す。
        bool bound = false;
        AssetRef bound_clip;

        // 結び付けに失敗した入力。同じクリップと提供実装のあいだは、毎フレームやり直さない（確保を繰り返さない）。
        bool bind_failed = false;
        AssetRef failed_clip;
        const void* failed_provider = nullptr;

        const HumanoidRestPose* rest_pose = nullptr;
        const Asset::AnimationClip* clip = nullptr;
        float hips_scale = 1.0f;
        std::vector<Target> targets;
        std::vector<VrmConstraintTarget> constraint_targets;
        // clip->tracks と同じ並び。毎フレーム使い回す（確保しない）。
        std::vector<SampledTrackPose> poses;
    };
}
