#pragma once

#include <cstdint>

namespace SDEngine::RenderPipeline
{
    // CSM の分割の数の上限。
    constexpr uint32_t MAX_SHADOW_CASCADES = 4;
    // シャドウアトラスの 1 辺（Point と Spot の影）。
    constexpr uint32_t SHADOW_ATLAS_SIZE = 4096;

    // Directional の PCF の窓の半径の上限（テクセル。4 で 9 x 9）。Shadows.hlsli のループの回数を決める。
    constexpr uint32_t MAX_DIRECTIONAL_PCF_RADIUS = 4;

    // Directional の影のフィルタ（FR-RND-09）。Asset::DirectionalShadowFilter と同じ値。
    enum class DirectionalShadowFilter : uint32_t
    {
        Pcf5x5 = 0,
        Pcss = 1,
    };

    // 影の設定（Render Pipeline Asset の Shadows。Inspector の設計の値が既定）。Render Pipeline Asset の Inspector
    // ができたら、そこから値を受け取る。それまでは、この構造体の既定値を使う。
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
        // 分割の対数と均等の混ぜ方（0.5 で半分ずつ）。
        float split_lambda = 0.5f;
        // Directional の影のフィルタ。
        DirectionalShadowFilter directional_filter = DirectionalShadowFilter::Pcf5x5;
        // Directional の PCF の窓の半径（テクセル。0 から MAX_DIRECTIONAL_PCF_RADIUS）。0 でフィルタ無し、2 で 5 x 5。
        uint32_t directional_pcf_radius = 2;
        // PCSS の太陽の視直径（度）。半影の幅 = (受け手の深さ - 遮蔽物の平均の深さ) * tan(視直径)。
        float pcss_angular_diameter_degrees = 0.53f;
        // PCSS の遮蔽物探索とフィルタのサンプル数（シェーダの定数と同じ値）。
        uint32_t pcss_blocker_samples = 16;
        uint32_t pcss_filter_samples = 32;
    };
}
