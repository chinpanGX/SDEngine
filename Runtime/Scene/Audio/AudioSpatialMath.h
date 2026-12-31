#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"
#include "Scene/Audio/AudioGain.h"
#include "Scene/Audio/AudioSource.h"

namespace SDEngine::Scene
{
    // 距離から決まる大きさ。いつも 0〜1。distance が有限でなければ 0。
    // Min Distance と Max Distance は、0 以上に収めて使う。数でない値は、既定値（1 と 500）として扱う。
    // 2 つを互いに収めない。Logarithmic は Min Distance だけ、Custom は Max Distance だけを見る。
    [[nodiscard]] float ComputeRolloff(const AudioSource& source, float distance);

    // 位置から決まる、モノラルの音の左右の倍率。2 乗の和は、いつも 1。
    // offset は、Audio Listener から見た音の位置（x が右、y が上、z が前。メートル）。向きだけを使う。
    // 長さが 0 か、有限でない成分があれば、真ん中（左右とも 0.7071）。
    [[nodiscard]] PanGains ComputeStereoGains(const Vector3& offset);

    // 1 つの音の、このフレームの位置の値。
    struct AudioSpatialState
    {
        float rolloff = 1.0f;
        PanGains gains;
    };

    struct AudioVoiceGains
    {
        float left = 1.0f;
        float right = 1.0f;
        // ステレオの左の音を右へ、右の音を左へ出す倍率。モノラルでは 0。
        float left_to_right = 0.0f;
        float right_to_left = 0.0f;
    };

    // Stereo Pan、位置、Spatial Blend を 1 つにまとめる。Spatial Blend が 0 なら、ComputePanGains と同じ値。
    // Stereo Pan は、位置を見ない側だけに掛かる。ステレオの音は、位置を見る側で左右を足してから振り分ける
    // （半分にしないので、左右が同じ音はモノラルの 2 倍になる）。
    [[nodiscard]] AudioVoiceGains ComputeVoiceGains(const AudioSource& source, uint32_t channel_count,
                                                    const AudioSpatialState& spatial);
}
