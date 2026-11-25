#pragma once

#include <vector>

#include "Asset/Vrm/HumanoidBone.h"
#include "Core/Math.h"

namespace SDEngine::Asset
{
    // 回転のキー。値はクォータニオン（x, y, z, w。左手系。D-CNV-01）。
    struct RotationKey
    {
        float time = 0;
        Float4 value = {0, 0, 0, 1};
    };

    // 移動のキー。値は左手系（D-CNV-01）。
    struct TranslationKey
    {
        float time = 0;
        Float3 value;
    };

    // Humanoid のボーン 1 つのトラック。回転のキーと移動のキーは別に持つ（片方だけのこともある）。
    struct BoneTrack
    {
        HumanoidBoneName bone;
        // .vrma のノードのローカルの回転と移動（レストの姿勢。体格の変換（FR-ANIM-02）で使う）。
        Float4 rest_rotation = {0, 0, 0, 1};
        Float3 rest_translation;
        // 時刻の昇順。補間は LINEAR だけ（Q-ANIM-02）。補間そのものは再生位置の姿勢を求めるとき（FR-ANIM-02）に行う。
        std::vector<RotationKey> rotation_keys;
        std::vector<TranslationKey> translation_keys;
    };

    // .vrma（VRM Animation）を読んだ CPU のデータ。GPU には渡さない（D-ENG-53）。
    struct AnimationClip
    {
        std::vector<BoneTrack> tracks;

        // 全トラックのキーの時刻の最大値（秒）。キーが無ければ 0。
        [[nodiscard]] float GetLength() const;
    };
}
