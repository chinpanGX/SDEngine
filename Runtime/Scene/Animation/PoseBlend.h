#pragma once

#include <span>

#include "Core/Math.h"

namespace SDEngine::Scene
{
    // ボーン 1 つのローカルの姿勢。体格に合わせたあとの値。
    struct BonePose
    {
        Float4 rotation = {0, 0, 0, 1};
        Float3 position;
    };

    // weight は to の割合（0〜1）。3 つの並びは同じ長さ。out は from と同じ並びでもよい。確保しない。
    // 回転は、近い側の符号にそろえて線形に混ぜ、長さを 1 にする。真逆で長さが出ないときは from を使う。
    void BlendPoses(std::span<const BonePose> from, std::span<const BonePose> to, float weight,
                    std::span<BonePose> out);

    // 3 つ以上の姿勢を、重みを掛けて足す。BeginPoseSum、AddPose を姿勢の数だけ、FinishPoseSum の順に呼ぶ。確保しない。
    // 回転は、それまでの和に近い側の符号で足すので、足す順で結果が変わる。
    void BeginPoseSum(std::span<BonePose> sum);
    void AddPose(std::span<const BonePose> pose, float weight, std::span<BonePose> sum);
    // weight_sum が 1 より小さければ、足りない分を rest で足す。最後に、回転の長さを 1 にする。
    void FinishPoseSum(std::span<const BonePose> rest, float weight_sum, std::span<BonePose> sum);
}
