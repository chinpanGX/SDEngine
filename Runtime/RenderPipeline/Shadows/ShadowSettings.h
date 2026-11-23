#pragma once

#include <cstdint>

namespace SDEngine::RenderPipeline
{
    // CSM の分割の数の上限（D-RND-05）。
    constexpr uint32_t MAX_SHADOW_CASCADES = 4;
    // シャドウアトラスの 1 辺（Point と Spot の影。D-RND-05）。
    constexpr uint32_t SHADOW_ATLAS_SIZE = 4096;

    // 影の設定（Render Pipeline Asset の Shadows。S-10 の値が既定。FR-RND-04）。Render Pipeline Asset の Inspector
    // （FR-INS-09）ができたら、そこから値を受け取る。それまでは、この構造体の既定値を使う。
    struct ShadowSettings
    {
        // Directional の影が届く距離（m）。
        float max_distance = 150.0f;
        // CSM の分割の数（1 から MAX_SHADOW_CASCADES）。
        uint32_t cascade_count = 4;
        // CSM の 1 枚の解像度。
        uint32_t resolution = 2048;
        // Point と Spot の 1 枚のタイルの 1 辺（Point は 1 面ごとに 1
        // 枚）。カメラからの距離で変える形は、要るようになったら ここに足す。
        uint32_t additional_light_tile_size = 512;
        // 分割の対数と均等の混ぜ方（0.5 で半分ずつ。D-RND-05）。
        float split_lambda = 0.5f;
    };
}
