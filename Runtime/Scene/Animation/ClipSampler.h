#pragma once

#include <span>

#include "Asset/Vrm/AnimationClip.h"
#include "Core/Math.h"

namespace SDEngine::Scene
{
    // 1 トラックの、ある時刻の姿勢。キーが無い成分は has_* が false。
    struct SampledTrackPose
    {
        bool has_rotation = false;
        Float4 rotation = {0, 0, 0, 1};
        bool has_translation = false;
        Float3 translation;
    };

    // 再生位置（秒）をクリップの範囲に収める。ループなら length で折り返し（t == length は 0）、
    // ループなしなら 0〜length に止める。length が 0 以下なら 0。
    [[nodiscard]] double WrapClipTime(double time, float length, bool loop);

    // 時刻 time のトラックごとの姿勢を out に書く（out.size() は clip.tracks.size() 以上）。
    // 移動は線形、回転は最短経路の球面線形補間。最初のキーより前は最初の値、最後のキーより後は最後の値。
    // 確保をしない（D-ENG-37）。
    void SampleClip(const Asset::AnimationClip& clip, double time, std::span<SampledTrackPose> out);
}
