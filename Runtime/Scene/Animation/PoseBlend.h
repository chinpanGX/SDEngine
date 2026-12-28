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
}
