#pragma once

#include <cstdint>
#include <functional>

#include "RenderPipeline/LightingStats.h"

namespace SDEngine::RenderPipeline
{
    class DebugViewSettings;

    // 「Material」パネルと「Lighting」パネル（FR-DBG-07）が読み書きする元。どちらも Scene View と同じ
    // DebugViewSettings の view_id を読み書きする（Q-DBG-04）。渡したものは、解除（nullptr を渡す）まで生かしておく。
    // メインスレッドだけで呼ぶ。
    void SetMaterialDebugPanelSource(DebugViewSettings* settings, int32_t view_id);

    // lighting_stats は、LightingStats を返す関数（空でもよい。空のときは dropped_light_count を書かない）。
    void SetLightingDebugPanelSource(DebugViewSettings* settings, int32_t view_id,
                                     std::function<LightingStats()> lighting_stats);
}
