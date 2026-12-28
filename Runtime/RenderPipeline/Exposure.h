#pragma once

#include <cstdint>
#include <span>

namespace SDEngine::RenderPipeline
{
    // 絞り N、シャッター速度 t [s]、ISO S から EV100 を求める。式の出典は、Lagarde と de Rousiers 2014
    // "Moving Frostbite to Physically Based Rendering 3.0"（SIGGRAPH 2014 のコースノート）の 5.1 節。
    // EV100 = log2(N^2 / t * 100 / S)。float で、シェーダ（Exposure.hlsli）と同じ順に計算する。
    [[nodiscard]] float ComputeEv100(float aperture, float shutter_speed, float iso) noexcept;

    // 露出係数 = 1 / (1.2 * 2^EV100)。Scene Color（放射輝度）にこの値を掛けると、1.0 が白になる。
    [[nodiscard]] float ComputeExposureFromEv100(float ev100) noexcept;

    // 自動露出のヒストグラムのビン数。
    inline constexpr uint32_t EXPOSURE_HISTOGRAM_BIN_COUNT = 128;

    // 輝度（放射輝度の Y）から EV100 を求める。EV100 = log2(L * 100 / 12.5)（反射光メーターの定数 K = 12.5）。
    [[nodiscard]] float ComputeEvFromLuminance(float luminance) noexcept;

    // 輝度を、[ev_min, ev_max] を 128 等分したビンの番号にする。範囲の外は両端のビンに入れる。輝度 0 以下は 0。
    [[nodiscard]] uint32_t ComputeHistogramBin(float luminance, float ev_min, float ev_max) noexcept;

    // 測光の重み（整数。CPU と HLSL で同じ）。u、v は 0〜1 の画面座標。
    // mode: 0 Average（常に 1）、1 Spot（中心から半径 0.05 の中だけ 1、外は 0）、
    //       2 Center Weighted（中心から半径 0.25 の中は 4、外は 1）。
    [[nodiscard]] uint32_t ComputeMeteringWeight(int32_t mode, float u, float v) noexcept;

    // ヒストグラムから目標の EV を求める。度数の累積が low_percent〜high_percent（0〜100）の範囲にある分の、
    // ビンの中心の EV の平均を、[limit_min, limit_max] に収めたあと compensation を引く。
    // ヒストグラムが空なら fallback_ev を返す。
    [[nodiscard]] float ComputeTargetEv(std::span<const uint32_t> bins, float ev_min, float ev_max, float low_percent,
                                        float high_percent, float limit_min, float limit_max, float compensation,
                                        float fallback_ev) noexcept;

    // EV を目標へ近づける（指数。Progressive）。目標が現在より大きい（暗所から明所）ときは speed_dark_to_light、
    // 小さいときは speed_light_to_dark を使う。
    [[nodiscard]] float AdaptEv(float current, float target, float delta_seconds, float speed_dark_to_light,
                                float speed_light_to_dark) noexcept;
}
