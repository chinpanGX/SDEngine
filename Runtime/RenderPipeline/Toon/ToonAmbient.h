#pragma once

#include "Shaders/MToonShading.h"

namespace SDEngine::RenderPipeline::ToonAmbient
{
    // GI Equalization に渡す環境光の SH9（D-TOON-09）。SH9 ができるまでは、IBL のスタブ（LightingStubs.hlsli の
    // SampleIblDiffuseStub）と同じ一様な放射輝度 1（白）を、L0 の係数の形で返す。L0 の基底は 1/(2 sqrt(pi)) なので、
    // 放射輝度 1 の係数は 2 sqrt(pi)。「大気散乱の空と環境光」（FR-RND-05）ができたら、この関数の中身だけを差し替える。
    [[nodiscard]] MToonSh9 Constant() noexcept;
}
