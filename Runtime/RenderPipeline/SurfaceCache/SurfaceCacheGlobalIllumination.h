#pragma once

#include <cstdint>

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // Surface Cache GI の State（登録は SurfaceCacheGlobalIllumination.cpp）。
    enum class SurfaceCacheState : int32_t
    {
        Disabled,
        Enabled,
    };

    // Surface Cache GI の Volume のオーバーライド（FR-GI-03 の決めたこと 8。D-GI-05）。
    // Renderer Feature（SurfaceCacheGIFeature）は ON / OFF だけで、設定はここに持つ。
    struct SurfaceCacheGlobalIllumination : VolumeComponent
    {
        EnumParameter<SurfaceCacheState> state{SurfaceCacheState::Enabled};
        // 一番粗い段の立方体の 1 辺（m）。一番細かいセルは size / 256。
        MinFloatParameter size{64.0f, 1.0f};
        // パッチ 1 つが 1 回の Trace で飛ばすレイの数。
        ClampedFloatParameter sample_count{2.0f, 1.0f, 16.0f};
        // 時間方向のならし（0 でならさない。蓄積の重みは max(1 / (n + 1), 1 - この値)）。
        ClampedFloatParameter temporal_smoothing{0.9f, 0.0f, 1.0f};
        // 有効なら、一番粗い段の外へ出たレイを SH9 の環境光で終える。
        BoolParameter distance_fallback{false};
    };
}
