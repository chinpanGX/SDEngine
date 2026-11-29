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

    // Final が出力に書くときの符号化。値は Final.hlsl の OUTPUT_ENCODING_* と同じ。
    enum class OutputEncoding : uint32_t
    {
        None = 0,  // 線形のまま書く（_SRGB の形式は、書き込みで GPU が符号化する）
        Srgb = 1,  // sRGB の伝達関数を掛ける（Rgba8Unorm）
        Pq = 2,    // HDR10: Rec. 2020 に直して PQ（ST 2084）を掛ける（Rgb10A2Unorm）
        ScRgb = 3, // scRGB: 線形の Rec. 709 で、1.0 = 80 nit（Rgba16Float）
        // FXAA の前の HDR（FR-RND-10）。nit にする前の線形の値を中間のテクスチャに書く。出力には使わない
        LinearHdr = 4,
    };

    // Final のルート定数。Final.hlsl の cbuffer と同じ並び。grain_intensity が 0 なら Film Grain は掛けない。
    struct FinalConstants
    {
        uint32_t input_index = 0;
        uint32_t output_encoding = 0; // OutputEncoding
        uint32_t dither = 0;
        uint32_t grain_index = 0;
        float grain_intensity = 0.0f;
        float grain_response = 0.8f;
        float grain_offset[2] = {0.0f, 0.0f}; // フレームごとにずらす、ノイズテクスチャの UV の起点
        // 出力の画素から入力の画素を出す: (出力の画素 - output_offset) * input_scale。
        // 既定（0 と 1）は、同じ画素を読む。
        float output_offset[2] = {0.0f, 0.0f};
        float input_scale[2] = {1.0f, 1.0f};
        // HDR 出力（Pq と ScRgb）のときだけ使う。Final の入力の 1.0 を paper_white（nit）にして、
        // min_nits から max_nits に切る。Tonemapping のオーバーライドの値。
        float paper_white = 300.0f;
        float min_nits = 0.005f;
        float max_nits = 1000.0f;
        // カメラの背景の色。fill_background が 1 なら、深度が 0 の画素を background_color で塗る。
        uint32_t background_depth_index = 0;
        uint32_t fill_background = 0;
        float background_color[3] = {0.0f, 0.0f, 0.0f}; // リニア RGB の表示色
    };
    static_assert(sizeof(FinalConstants) == 20 * sizeof(uint32_t));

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

    // Screen Space Lens Flare のルート定数。ScreenSpaceLensFlare.hlsl の cbuffer と同じ並び。
    // source_index、second_index、mip_level は、パスごとに描く直前に入れる。ほかは MakeLensFlarePlan が入れる。
    struct LensFlareConstants
    {
        uint32_t source_index = 0;
        uint32_t second_index = 0;
        float tint[3] = {1.0f, 1.0f, 1.0f};
        float first_intensity = 0.0f;
        float secondary_intensity = 0.0f;
        float warped_intensity = 0.0f;
        float warped_scale[2] = {1.0f, 1.0f}; // シェーダへ渡す形（x は縦横比 / 値、y は 1 / 値）
        uint32_t samples = 1;
        float sample_dimmer = 0.5f;
        float vignette = 1.0f;
        float starting_position = 1.25f;
        float scale = 1.5f;
        float streaks_intensity = 0.0f;
        float chromatic_aberration = 0.0f;
        float streaks_threshold = 0.0f;
        float streaks_length = 0.0f;
        float anamorphism[2] = {0.0f, 0.0f}; // ストリークの向き
        float mip_level = 0.0f;              // ストリークのくり返しの番号
        float ratio = 1.0f;                  // 画面に対する、描く大きさの割る数
        float intensity = 0.0f;
    };
    static_assert(sizeof(LensFlareConstants) == 24 * sizeof(uint32_t));

    // ストリークを伸ばすパスの数の上限と、ならすパスの数（URP は、長い辺の log2 回と 2 回）。
    inline constexpr uint32_t LENS_FLARE_MAX_STREAK_DOWNSAMPLES = 16;
    inline constexpr uint32_t LENS_FLARE_STREAK_UPSAMPLES = 2;

    // Screen Space Lens Flare の描く大きさ、読む Bloom の段、ストリークのくり返しの数。active が false なら効かない。
    struct LensFlarePlan
    {
        bool active = false;
        uint32_t width = 0; // 画面を Resolution（2、4、8）で割った大きさ
        uint32_t height = 0;
        uint32_t bloom_mip = 0;         // 読む Bloom の段（0 が最初の縮小の大きさ）
        uint32_t streak_iterations = 0; // 0 ならストリークを作らない
        LensFlareConstants constants;
    };

    // VolumeStack の値から Lens Flare の計画を作る（URP 17.7.0 と同じ換算）。bloom の段が無ければ効かない。
    [[nodiscard]] LensFlarePlan MakeLensFlarePlan(const VolumeStack& stack, const BloomPlan& bloom, uint32_t width,
                                                  uint32_t height);
}
