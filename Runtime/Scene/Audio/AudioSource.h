#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 距離で音を小さくする形。
    enum class AudioRolloffMode : int32_t
    {
        // Min Distance の先で、距離に反比例して小さくなる。Max Distance は見ない。
        Logarithmic,
        // Min Distance から Max Distance まで、直線で 0 になる。
        Linear,
        // volume_rolloff_curve の値を使う。Min Distance は見ない。
        Custom,
    };

    // 音を鳴らす部品（データだけ）。再生中だけ鳴る。範囲の外の値は、鳴らすときに範囲に収める（部品の値は変えない）。
    // 鳴っている途中で audio_clip を別の音か空に替えると、止まる。自動では鳴らし直さない。
    struct AudioSource
    {
        bool enabled = true;
        AssetRef audio_clip;
        // 音を出す先の、Audio Mixer のグループ。空なら、グループを通さずに鳴る。
        AssetRef output;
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
        // 0（位置を見ない）〜1（Audio Listener からの距離と向きで、大きさと左右が決まる）。
        // 1 に近いほど、Stereo Pan は効かなくなる。
        float spatial_blend = 0.0f;
        // 0〜5。Audio Source と Audio Listener の動きで Pitch が変わる強さ。0 なら変わらない。
        float doppler_level = 1.0f;
        // 0〜360 度。左の音と右の音の向きの開き。180 で左右が同じ、360 で左右が逆になる。
        float spread = 0.0f;
        AudioRolloffMode volume_rolloff = AudioRolloffMode::Logarithmic;
        // メートル。0 以上。この距離までは、小さくならない。
        float min_distance = 1.0f;
        // メートル。0 以上。Min Distance と互いに収めない。Linear はここで 0 になり、Custom はここで曲線の右端になる。
        float max_distance = 500.0f;
        // Custom の形。横軸は 距離 ÷ Max Distance（0〜1）、縦軸は大きさ（0〜1 に収めて使う）。
        Curve volume_rolloff_curve{
            .keys = {CurveKey{.time = 0.0f, .value = 1.0f}, CurveKey{.time = 1.0f, .value = 0.0f}}};
    };
}
