#pragma once

#include <cstdint>

#include "RenderPipeline/SurfaceCache/SurfaceCacheQuality.h"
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

    // Surface Cache GI の Volume のオーバーライド。並びは仕様書（FR-GI-05）の 9 項目の順。
    // Renderer Feature（SurfaceCacheGIFeature）は ON / OFF だけで、設定はここに持つ。
    // パスに渡す値は ResolveSurfaceCacheSettings()（SurfaceCacheSettings.h）で決める。
    struct SurfaceCacheGlobalIllumination : VolumeComponent
    {
        // Disabled なら SCGI のパスを飛ばす（キャッシュは残す）。
        EnumParameter<SurfaceCacheState> state{SurfaceCacheState::Enabled};
        // 間接拡散に掛ける倍率。暫定（FR-GI-05 の決めたこと 4）。
        MinFloatParameter intensity{1.0f, 0.0f};
        // Low / Medium / High は段の値を使い、Custom のときだけ size、distance_fallback、sample_count の欄を使う。
        // 暫定（FR-GI-05 の決めたこと 4）。
        EnumParameter<SurfaceCacheQuality> quality{SurfaceCacheQuality::Medium};
        // 一番粗い段の立方体の 1 辺（m）。一番細かいセルは size / 256。
        MinFloatParameter size{64.0f, 1.0f};
        // 有効なら、一番粗い段の外へ出たレイを SH9 の環境光で終える。
        BoolParameter distance_fallback{false};
        // パッチ 1 つが 1 回の Trace で飛ばすレイの数（resolve で整数に丸める）。
        ClampedFloatParameter sample_count{2.0f, 1.0f, 16.0f};
        // 蓄積したサンプルが WARM_UP_SAMPLE_THRESHOLD 未満のパッチに、レイの数を掛ける倍率。
        // 暫定（FR-GI-05 の決めたこと 4）。
        ClampedFloatParameter warm_up_sample_multiplier{4.0f, 1.0f, 8.0f};
        // 時間方向のならし（0 でならさない。蓄積の重みは max(1 / (n + 1), 1 - この値)）。
        ClampedFloatParameter temporal_smoothing{0.9f, 0.0f, 1.0f};
        // 1 フレームで更新するパッチの数の上限（resolve で整数に丸める）。暫定（FR-GI-05 の決めたこと 4）。
        ClampedFloatParameter patch_budget{16384.0f, 1024.0f, 262144.0f};
    };
}
