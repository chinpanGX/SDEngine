#pragma once

#include <cstdint>

namespace SDEngine::RenderPipeline
{
    class VolumeStack;

    // Uber の効果の旗（UberConstants::flags）。Uber.hlsl の UBER_FLAG_* と同じ値にする。
    inline constexpr uint32_t UBER_FLAG_LENS_DISTORTION = 1u << 0;
    inline constexpr uint32_t UBER_FLAG_CHROMATIC_ABERRATION = 1u << 1;
    inline constexpr uint32_t UBER_FLAG_BLOOM = 1u << 2;
    inline constexpr uint32_t UBER_FLAG_BLOOM_DIRT = 1u << 3;
    inline constexpr uint32_t UBER_FLAG_VIGNETTE = 1u << 4;
    inline constexpr uint32_t UBER_FLAG_VIGNETTE_ROUNDED = 1u << 5;

    // Uber のルート定数（24 個で埋まる。Uber.hlsl の cbuffer と同じ並び）。float は float のまま持ち、
    // SetRootConstants に渡すときに uint32 の列として読む。
    struct UberConstants
    {
        uint32_t scene_color_index = 0;
        uint32_t lut_index = 0;
        uint32_t exposure_index = 0; // 露出のバッファの SRV（[16] が Uber の掛ける値。0 なら掛けない）
        uint32_t flags = 0;
        uint32_t bloom_index = 0;
        uint32_t dirt_index = 0;
        float dirt_intensity = 0.0f;
        float bloom_tint[3] = {0.0f, 0.0f, 0.0f}; // Tint に Intensity を掛けた値
        float lens_intensity = 0.0f;
        float lens_x_multiplier = 1.0f;
        float lens_y_multiplier = 1.0f;
        float lens_center[2] = {0.5f, 0.5f};
        float lens_scale = 1.0f;
        float chromatic_aberration_intensity = 0.0f;
        float vignette_color[3] = {0.0f, 0.0f, 0.0f};
        float vignette_center[2] = {0.5f, 0.5f};
        float vignette_intensity = 0.0f;
        float vignette_smoothness = 0.2f;
    };
    static_assert(sizeof(UberConstants) == 24 * sizeof(uint32_t));

    // Final のルート定数。Final.hlsl の cbuffer と同じ並び。grain_intensity が 0 なら Film Grain は掛けない。
    struct FinalConstants
    {
        uint32_t input_index = 0;
        uint32_t encode_srgb = 0;
        uint32_t dither = 0;
        uint32_t grain_index = 0;
        float grain_intensity = 0.0f;
        float grain_response = 0.8f;
        float grain_offset[2] = {0.0f, 0.0f}; // フレームごとにずらす、ノイズテクスチャの UV の起点
    };
    static_assert(sizeof(FinalConstants) == 8 * sizeof(uint32_t));

    // Bloom の段の数と寸法（URP の Bloom と同じ求め方）。levels が 0 なら Bloom は効かない。
    struct BloomPlan
    {
        uint32_t levels = 0;
        uint32_t base_width = 0; // 最初の縮小後の大きさ（Downscale が Half なら半分、Quarter なら 1/4）
        uint32_t base_height = 0;
        float threshold = 0.0f;
        float clamp = 0.0f;
        float scatter = 0.0f;
        bool high_quality = false;
    };

    [[nodiscard]] BloomPlan MakeBloomPlan(const VolumeStack& stack, uint32_t width, uint32_t height);

    // VolumeStack の値から、Uber の効果の旗と値を埋める（Scene Color、LUT、Bloom、Dirt の番号は呼び出し側）。
    void FillUberEffects(const VolumeStack& stack, const BloomPlan& bloom, UberConstants& constants);

    // Dirt の SRV の番号を入れる。0（引けなかった）なら Dirt の旗を下ろして掛けない。
    void ApplyDirtTexture(UberConstants& constants, uint32_t dirt_index);

    // VolumeStack の値から、Film Grain の強さ、応答、フレームごとのずれを埋める（テクスチャの番号は呼び出し側）。
    void FillFinalEffects(const VolumeStack& stack, uint32_t frame, FinalConstants& constants);
}
