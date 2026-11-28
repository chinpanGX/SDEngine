#pragma once

#include <cstdint>

namespace SDEngine::RenderPipeline
{
    // ビューの Anti-aliasing（FR-RND-06。URP の Camera の Anti-aliasing）。値は明示し、振り直さない
    // （D-ENG-62 (1)）。任意の FXAA（FR-RND-10）は後ろに足す。
    enum class AntiAliasingMode : int32_t
    {
        None = 0,
        TemporalAntiAliasing = 1,
    };
}
