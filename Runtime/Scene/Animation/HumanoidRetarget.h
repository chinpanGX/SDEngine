#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "Asset/Vrm/AnimationClip.h"
#include "Asset/Vrm/VrmModel.h"
#include "Core/Math.h"
#include "Scene/Animation/VrmConstraint.h"

namespace SDEngine::Scene
{
    // モデルの Humanoid のボーン 1 つの、レストの姿勢（VRM Animation の変換式の L と W）。
    struct HumanoidBoneRest
    {
        Asset::HumanoidBoneName bone;
        // ModelData::nodes の添字。
        uint32_t node = 0;
        // L: ボーンのレストのローカル回転。
        Float4 local_rotation = {0, 0, 0, 1};
        // W: ボーンの親のレストのワールド回転（祖先すべてのレストのローカル回転の積。根なら単位）。
        Float4 parent_world_rotation = {0, 0, 0, 1};
    };

    // モデル（VRM）から前もって求める、レストの値。
    struct HumanoidRestPose
    {
        std::vector<HumanoidBoneRest> bones;
        // VrmModel::node_constraints と同じ順。先に計算するものから並ぶ。
        std::vector<VrmConstraintRest> constraints;
        // Hips のレストのワールドの高さ（y）。
        float hips_height = 0;

        [[nodiscard]] const HumanoidBoneRest* Find(const Asset::HumanoidBoneName& bone) const;
    };

    [[nodiscard]] HumanoidRestPose MakeHumanoidRestPose(const Asset::VrmModel& model);

    // Hips の移動の倍率 = モデルの腰の高さ / .vrma のレストの腰の高さ。
    // .vrma に hips のトラックが無い、またはレストの高さが 0 以下なら 1。
    [[nodiscard]] float ComputeHipsScale(const HumanoidRestPose& rest, const Asset::AnimationClip& clip);

    // 正規化されたローカル回転 N を、モデルのボーンのローカル回転にする。
    // VRM Animation の仕様（正規化した Humanoid。レストのワールド回転が単位）の定義: ボーンの
    // ワールド回転の変化を、ワールドの軸で見て同じにする。列ベクトルの規約で書くと
    //   B.local = W⁻¹ · N · W · L
    // （W: 親のレストのワールド回転、L: ボーンのレストのローカル回転）。
    // DirectX の XMQuaternionMultiply(q1, q2) は q1 を先に当てるので、実装は L, W, N, W⁻¹ の順に掛ける。
    // .vrma のレストの回転は単位（T ポーズ）と仮定する。
    [[nodiscard]] Float4 RetargetRotation(const HumanoidBoneRest& rest, const Float4& normalized);

    // Hips の移動: .vrma の値に倍率を掛ける。
    [[nodiscard]] Float3 RetargetHipsTranslation(const Float3& vrma_translation, float hips_scale);
}
