#pragma once

#include <cstdint>
#include <vector>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // VRM の Humanoid に .vrma のクリップを当てるコンポーネント（FR-ANIM-02）。
    // このエンティティの子孫のうち VrmNodeReference を持つものが、動かすボーン。再生位置は持たない
    // （実行中の値は AnimatorPlaybackState）。
    struct Animator
    {
        bool enabled = true;
        // .vrma のクリップ。
        std::vector<AssetRef> clips;
        // clips の何番目を再生するか。
        int32_t current_clip = 0;
        // 再生の速さ（1 が等速）。
        float speed = 1.0f;
        bool loop = true;
    };
}
