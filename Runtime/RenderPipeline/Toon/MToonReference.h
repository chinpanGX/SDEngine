#pragma once

#include "Core/Math.h"
#include "Shaders/MToonShading.h"

namespace SDEngine::RenderPipeline::MToonReference
{
    // MToon のシェーディングの CPU 参照実装（FR-TOON-02）。共通ヘッダ（MToonShading.h）を使わずに、
    // VRMC_materials_mtoon 1.0 の式を double で別に書く。受け入れ条件 (2)、(3) の比べる相手。
    [[nodiscard]] double ShadingFactor(const MToonSurface& surface, const MToonLight& light);
    [[nodiscard]] Double3 DirectLight(const MToonSurface& surface, const MToonLight& light);
    [[nodiscard]] Double3 GlobalIllumination(const MToonSurface& surface, const MToonSh9& sh9);
    [[nodiscard]] Double3 Rim(const MToonSurface& surface, const Double3& lighting);
    [[nodiscard]] Double3 Emission(const MToonSurface& surface);
    [[nodiscard]] Double3 ApplyNormalMap(const MToonNormalMapInput& input);
    [[nodiscard]] Double3 Shade(const MToonShadeInput& input);
}
