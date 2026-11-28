#pragma once

#include <array>

#include "RenderPipeline/AtmosphereParameters.h"

namespace SDEngine::Tests
{
    // 大気散乱の CPU 参照（double。LUT を使わない。FR-RND-05 受け入れ条件 4）。
    // 式は Runtime/Shaders/AtmosphereCommon.hlsli と Atmosphere.hlsl と同じ（Hillaire 2020）。違いは、
    // 透過率を LUT でなく直接積分すること、視線と透過率の刻みを細かくすること、Ψms を高さと mu_s の表にすること。
    struct AtmosphereReferenceSteps
    {
        int view = 256;          // 視線の積分の刻み
        int transmittance = 256; // 太陽までの透過率の積分の刻み
    };

    struct ReferenceVec3
    {
        double x = 0, y = 0, z = 0;
    };

    // 太陽は xy 平面の中（太陽の水平の向きが +x）。dir は単位ベクトル（up は +y）。
    class AtmosphereReference
    {
      public:
        AtmosphereReference(const RenderPipeline::AtmosphereParameters& parameters,
                            const AtmosphereReferenceSteps& steps);

        // 向き dir の空の放射輝度（RGB）。
        [[nodiscard]] std::array<double, 3> Radiance(const ReferenceVec3& dir) const;

        // 空気遠近の CPU 参照（FR-TOD-04）。カメラから向き dir へ distance_km まで積分した値で、[0..2] が散乱光、
        // [3] が RGB の平均の透過率。式は Runtime/Shaders/AerialPerspectiveLut.hlsl と同じ（地面で打ち切らず、
        // 地面の下は高さ 10 m へ押し上げ、地面の反射は足さない）。違いは、LUT を使わないことと、刻みが細かいこと。
        [[nodiscard]] std::array<double, 4> IntegrateAerialPerspective(const ReferenceVec3& dir,
                                                                       double distance_km) const;

      private:
        static constexpr int PSI_HEIGHTS = 25;
        static constexpr int PSI_ANGLES = 65;

        // Ψms の表を線形補間で引く。altitude_ratio は (r - bottom) / (top - bottom)。
        [[nodiscard]] std::array<double, 3> LookupPsi(double altitude_ratio, double mu_s) const;

        RenderPipeline::AtmosphereParameters parameters;
        AtmosphereReferenceSteps steps;
        // Ψms の表: [高さの番号（h = (top - bottom) * (i / (n - 1))^2）][mu_s の番号（-1..1 を一様）]
        std::array<std::array<std::array<double, 3>, PSI_ANGLES>, PSI_HEIGHTS> psi_table{};
    };
}
