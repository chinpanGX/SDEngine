#pragma once

#include <array>

#include "Core/Math.h"
#include "RenderPipeline/Volume/Overrides/PhysicallyBasedSky.h"

namespace SDEngine::RenderPipeline
{
    // 大気散乱の物理パラメータ（FR-RND-05。D-RND-06）。距離は km。係数は Hillaire 2020 の地球の値（1/km）。
    struct AtmosphereParameters
    {
        float bottom_radius = 6360.0f;
        float top_radius = 6420.0f;
        float rayleigh_scale_height = 8.0f;
        float mie_scale_height = 1.2f;
        Float3 rayleigh_scattering{0.005802f, 0.013558f, 0.0331f};
        float mie_phase_g = 0.8f;
        Float3 mie_scattering{0.003996f, 0.003996f, 0.003996f};
        float ozone_center = 25.0f;
        Float3 mie_absorption{0.00444f, 0.00444f, 0.00444f};
        float ozone_half_width = 15.0f;
        Float3 ozone_absorption{0.00065f, 0.001881f, 0.000085f};
        float camera_height = 0.1f;
        Float3 ground_albedo{0.3f, 0.3f, 0.3f};
        Float3 sun_direction{0.0f, 1.0f, 0.0f}; // 太陽へ向かう単位ベクトル（up は +y）
        Float3 sun_color{1.0f, 1.0f, 1.0f};     // 色 × 照度（lux）。LUT の放射輝度の単位
        // テスト用。true のとき、空は全方向で sun_color の放射輝度になる（ホワイトファーネス）。
        bool uniform_environment = false;
    };

    // Volume の PhysicallyBasedSky と太陽から作る。
    [[nodiscard]] AtmosphereParameters MakeAtmosphereParameters(const PhysicallyBasedSky& sky, Float3 sun_direction,
                                                                Float3 sun_color) noexcept;

    // カメラ（惑星の表面から camera_height の高さ）から太陽までの大気の透過率（FR-TOD-03）。惑星に隠れていれば 0。
    // シェーダの SunTransmittance（Transmittance LUT）と同じ媒質を、CPU で直接積分する。
    [[nodiscard]] Float3 ComputeSunTransmittance(const AtmosphereParameters& p) noexcept;

    // シェーダの StructuredBuffer<float4> 8 個の並び（AtmosphereCommon.hlsli の LoadAtmosphere と同じ）。
    [[nodiscard]] std::array<float, 32> PackAtmosphereParameters(const AtmosphereParameters& p) noexcept;
}
