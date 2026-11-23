#pragma once

#include <cstdint>

namespace SDEngine::RenderPipeline
{
    // クラスタードライト（FR-RND-03）の統計。GPU から読み戻した値なので、フレーム・イン・フライトの数だけ遅れる。
    // テストとログが読み、Material / Lighting のデバッグ表示（FR-DBG-07）の Lighting パネルが読み取り専用で出す。
    struct LightingStats
    {
        // 1 クラスタの上限（MAX_LIGHTS_PER_CLUSTER）を超えて捨てた、ライトとクラスタの組の数。
        uint32_t dropped_light_count = 0;
        // 値を読み戻せたか（最初のフレームたちは false）。
        bool is_valid = false;
    };
}
