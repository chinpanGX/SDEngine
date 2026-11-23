#pragma once

#include "RenderPipeline/RenderScene.h"
#include "Shaders/MToonShading.h"

namespace SDEngine::RenderPipeline::ToonLightInput
{
    // 光 1 つを MToon の式に渡す値にする（決めたこと 3）。色 × 強さ（物理単位。D-CNV-04）に露出を掛ける。
    // 向きは、面から光源へ向かう単位ベクトル。shadow_attenuation は影の減衰（0 が影の中、1 が光の中）。
    [[nodiscard]] MToonLight Make(const RenderLight& light, const Float3& to_light, float exposure,
                                  float shadow_attenuation) noexcept;
}
