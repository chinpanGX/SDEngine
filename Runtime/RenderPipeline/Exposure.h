#pragma once

namespace SDEngine::RenderPipeline
{
    // 絞り N、シャッター速度 t [s]、ISO S から EV100 を求める（HDRP と Frostbite の式）。
    // EV100 = log2(N^2 / t * 100 / S)。float で、シェーダ（Exposure.hlsli）と同じ順に計算する。
    [[nodiscard]] float ComputeEv100(float aperture, float shutter_speed, float iso) noexcept;

    // 露出係数 = 1 / (1.2 * 2^EV100)。Scene Color（放射輝度）にこの値を掛けると、1.0 が白になる。
    [[nodiscard]] float ComputeExposureFromEv100(float ev100) noexcept;
}
