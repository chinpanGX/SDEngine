#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 音を鳴らす部品（データだけ）。再生中だけ鳴る。範囲の外の値は、鳴らすときに範囲に収める（部品の値は変えない）。
    // 鳴っている途中で audio_clip を別の音か空に替えると、止まる。自動では鳴らし直さない。
    struct AudioSource
    {
        bool enabled = true;
        AssetRef audio_clip;
        bool mute = false;
        // 再生を始めたとき、エンティティができたとき、無効から有効に戻したときに、初めから鳴らす。
        bool play_on_awake = true;
        bool loop = false;
        // 0〜256。小さいほど、同時に混ぜる声が上限を超えたときに残る。
        int32_t priority = 128;
        // 0〜1。
        float volume = 1.0f;
        // -3〜3。負の値は、逆の順に鳴らす。
        float pitch = 1.0f;
        // -1（左だけ）〜1（右だけ）。
        float stereo_pan = 0.0f;
    };
}
