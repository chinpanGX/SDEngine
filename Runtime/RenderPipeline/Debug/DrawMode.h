#pragma once

#include <cstdint>

namespace SDEngine::RenderPipeline
{
    // Scene View の描画モード（FR-SV-08）。値は通信にそのまま載る（D-ENG-62 (1)。振り直さない）。
    enum class DrawMode : int32_t
    {
        Shaded,
        Wireframe,
        ShadedWireframe,
    };

    // デバッグ表示（URP の Rendering Debugger の名前にそろえる）。None はツールバーの Lit。残りの項目は
    // Material / Lighting のデバッグ表示（FR-DBG-07）で、後ろに足す（値は振り直さない）。
    enum class DebugViewMode : int32_t
    {
        None,
        Albedo,
        Normal,
    };
}
