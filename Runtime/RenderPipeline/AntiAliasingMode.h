#pragma once

#include <cstdint>

namespace SDEngine::RenderPipeline
{
    // ビューの Anti-aliasing（URP の Camera の Anti-aliasing）。値は明示し、振り直さない。任意の FXAA は後ろに足す。
    enum class AntiAliasingMode : int32_t
    {
        None = 0,
        TemporalAntiAliasing = 1,
        // FR-RND-10: FXAA（URP の Fast Approximate Anti-aliasing）。Final のあとに 1 回だけ掛ける。
        FastApproximateAntiAliasing = 2,
    };
}
