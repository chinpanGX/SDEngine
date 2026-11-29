#pragma once

#include <cstdint>

namespace SDEngine::RenderPipeline
{
    // Scene View の描画モード。値は通信にそのまま載る（振り直さない）。
    enum class DrawMode : int32_t
    {
        Shaded,
        Wireframe,
        ShadedWireframe,
    };

    // デバッグ表示（URP の Rendering Debugger の名前にそろえる）。None はツールバーの Lit。残りの項目は
    // Material / Lighting のデバッグ表示で、後ろに足す（値は振り直さない）。
    enum class DebugViewMode : int32_t
    {
        None,
        Albedo,
        Normal,
        Smoothness,
        Metallic,
        AmbientOcclusion,
        LightingOnly,
        ShadowCascades,
        // Post / TAA パネルの表示。Post Process のあとに、露出を通さずに出す。
        MotionVectors,
        TaaHistoryRejection,
    };

    // デバッグ表示のうち、Deferred Lighting の結果に固定露出とトーンマップを通して出すもの（ライティングのみ、CSM
    // の分割。 URP の Lighting Debug Mode と同じ）。Material の表示は通さず、GBuffer
    // の値を線形のまま出す。
    [[nodiscard]] constexpr bool UsesExposureAndTonemap(DebugViewMode mode) noexcept
    {
        return mode == DebugViewMode::LightingOnly || mode == DebugViewMode::ShadowCascades;
    }
}
