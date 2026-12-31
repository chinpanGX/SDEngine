#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>

#include "Core/Math.h"
#include "Core/Result.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/PostProcess/ColorGradingLut.h"
#include "RenderPipeline/PostProcess/ExposureState.h"
#include "RenderPipeline/PostProcess/PostProcessEffects.h"
#include "RenderPipeline/TemporalAA/TemporalAntiAliasingPass.h"
#include "RenderPipeline/Upscale/IUpscaler.h"

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class Device;
    class GraphicsPipelineState;
    class RootSignature;
    class ShaderCompiler;
}

namespace SDEngine::RenderPipeline
{
    // 被写界深度の 1 段（フルスクリーンの三角形 1 回）。AddDepthOfFieldPasses が入れる。
    struct DepthOfFieldStage
    {
        RenderGraph::TextureHandle source;
        RenderGraph::TextureHandle blur; // Composite だけが読む、ぼかした色
        RenderGraph::TextureHandle output;
        uint32_t source_width = 0;
        uint32_t source_height = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        RenderHardwareInterface::GraphicsPipelineState* pipeline = nullptr;
    };

    // PP パイプラインのビューごとの状態。LUT と Uber、Final の PSO を持ち、フレームをまたぐ。
    // 毎フレーム書き換える値（パラメータ、大きさ、露出）もここに置き、パスの execute からはこのポインタ 1 つで読む（64
    // バイトの制限）。
    struct PostProcessViewState
    {
        [[nodiscard]] static Result<std::unique_ptr<PostProcessViewState>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            const RenderHardwareInterface::RootSignature& root, RenderHardwareInterface::ShaderCompiler& compiler,
            const std::filesystem::path& shader_directory, RenderHardwareInterface::Format output_format);

        ~PostProcessViewState();

        RenderHardwareInterface::DescriptorHeap* heap = nullptr;
        const RenderHardwareInterface::RootSignature* root = nullptr;
        std::unique_ptr<ColorGradingLut> lut;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> uber;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> final_pass;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> color_lookup; // Color Lookup
        // 背景の色から、Uber が掛ける露出の比を先に抜く（BackgroundExposure.hlsl）。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> background_exposure;

        // Render ごとに書き換える。
        ColorGradingParameters parameters;
        RenderGraph::TextureHandle uber_output;
        uint32_t width = 0;
        uint32_t height = 0;
        bool exposure_warned = false;       // Exposure の未実装の項目の警告を出したか（ビューごとに 1 回）
        uint64_t stack_hash = 0;            // VolumeStack のハッシュ（LUT の焼き直しの判定）
        float delta_seconds = 1.0f / 60.0f; // 前のフレームからの経過時間（秒）。呼び出し側が入れる（露出の適応）
        float camera_ev100 = 0.0f;          // カメラの EV100（Physical Camera の露出と、Fixed の基準）
        std::unique_ptr<ExposureState> exposure_state;         // 露出のバッファと計算
        OutputEncoding output_encoding = OutputEncoding::None; // Final の符号化。出力の形式に合わせる
        bool dither = false;                                   // カメラの Dithering
        // 呼び出し側が毎フレーム入れる。fill_background が true のフレームは、background_depth が 0 の画素
        // （何も描かれていない）が、カメラの背景の色で塗ってある。その画素は、自動露出の計測に入れない。
        // 背景の色は、シーンの明るさではないため。
        bool fill_background = false;
        std::array<float, 3> background_color = {0.0f, 0.0f, 0.0f}; // 塗った色（リニア RGB）
        RenderGraph::TextureHandle background_depth;
        // Final が出力に書く範囲（Game View が Res とパネルの大きさから決める）。呼び出し側が毎フレーム
        // 入れる。output_width が 0（既定）なら、出力の左上から width x height に等倍で書く。
        uint32_t output_x = 0;
        uint32_t output_y = 0;
        uint32_t output_width = 0;
        uint32_t output_height = 0;

        // Bloom とレンズ系の効果の入力。frame、dirt_index、grain_index は呼び出し側が AddPostProcessPasses の前に入れる
        // （Dirt と Film Grain のテクスチャの SRV の番号。0 なら引けていないので掛けない）。
        uint32_t frame = 0;
        uint32_t dirt_index = 0;
        uint32_t grain_index = 0;
        // Color Lookup。呼び出し側が入れる（lookup_index は LUT の SRV の番号。0 なら掛けない）。
        uint32_t lookup_index = 0;
        uint32_t lookup_size = 0; // LUT の 1 辺（幅 = lookup_size の 2 乗）
        float lookup_contribution = 0.0f;
        bool lookup_warned = false;
        RenderGraph::TextureHandle lookup_output;
        RenderGraph::TextureHandle final_input; // Final が読む（Color Lookup があればその出力、無ければ Uber の出力）
        // FXAA。fxaa は呼び出し側が AddPostProcessPasses の前に毎フレーム入れる。true なら、Final は
        // final_fxaa_input で fxaa_input に書き、FXAA のパスが final_fxaa（FinalFxaa.hlsl）で出力に書く。
        bool fxaa = false;
        RenderGraph::TextureHandle fxaa_input;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> final_fxaa_input;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> final_fxaa;
        // UI を重ねるときの中間のテクスチャ（描く大きさ、リニア）。final_fxaa_ui_target は、FXAA をそこへ書く PSO。
        RenderGraph::TextureHandle ui_target;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> final_fxaa_ui_target;
        // 同梱の Film Grain のノイズ（FilmGrainLookup の 0〜9）の SRV の番号。引いたら grain_loaded
        // を立てる（毎フレーム パスを作らないため）。
        std::array<uint32_t, 10> grain_lookup_srv{};
        std::array<bool, 10> grain_lookup_loaded{};
        UberConstants uber_constants;
        FinalConstants final_constants;
        BloomPlan bloom_plan;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> bloom_prefilter;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> bloom_downsample;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> bloom_upsample;
        static constexpr uint32_t MAX_BLOOM_LEVELS = 10;
        std::array<RenderGraph::TextureHandle, MAX_BLOOM_LEVELS> bloom_down{}; // 縮小の各段（0 が最初）
        std::array<RenderGraph::TextureHandle, MAX_BLOOM_LEVELS> bloom_up{};   // 引き伸ばしの各段
        RenderGraph::TextureHandle bloom_result;                               // Uber が読む Bloom

        LensFlarePlan lens_flare_plan;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> lens_flare_streak_prefilter;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> lens_flare_streak_downsample;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> lens_flare_streak_upsample;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> lens_flare_composition;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> lens_flare_write;
        static constexpr uint32_t MAX_LENS_FLARE_STREAK_PASSES =
            1 + LENS_FLARE_MAX_STREAK_DOWNSAMPLES + LENS_FLARE_STREAK_UPSAMPLES;
        // ストリークの各パスの出力（0 が Prefilter、続いて伸ばすパス、ならすパス）
        std::array<RenderGraph::TextureHandle, MAX_LENS_FLARE_STREAK_PASSES> lens_flare_streak{};
        RenderGraph::TextureHandle lens_flare_result; // フレア（Bloom に足す前）
        RenderGraph::TextureHandle lens_flare_output; // Bloom の結果にフレアを足したもの（bloom_result になる）

        // TAA。taa_inputs は呼び出し側が AddPostProcessPasses の前に毎フレーム入れる（history が
        // nullptr なら掛けない）。ほかは AddTemporalAntiAliasingPass が入れる。
        RenderHardwareInterface::Device* device = nullptr; // 履歴のテクスチャを作るのに使う
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> temporal_aa;
        TemporalAntiAliasingInputs taa_inputs;
        RenderGraph::TextureHandle taa_history; // 履歴の読む側（履歴が無効なフレームは無効のハンドル）
        RenderGraph::TextureHandle taa_output;  // 履歴の書く側。以降の PP が Scene Color として読む
        bool taa_history_valid = false;
        // アップスケーラ（FR-RND-08。今は TAAU）。upscale_input_width が 0 でなければ、Scene Color
        // はその大きさ（内部解像度）で、 パス 14 で TAA の代わりに出力の大きさ（width、height）にする。0
        // ならアップスケールしない。
        std::unique_ptr<IUpscaler> upscaler;
        uint32_t upscale_input_width = 0;
        uint32_t upscale_input_height = 0;
        // このフレームの射影に掛けたジッタ（内部解像度の画素の単位）。アップスケーラがサンプルの位置を求める。
        Float2 upscale_jitter = {};

        // カメラ。呼び出し側が AddPostProcessPasses
        // の前に毎フレーム入れる（被写界深度、モーションブラー、パニーニ投影）。
        float camera_fov_y = 1.0471976f; // 縦の画角（ラジアン）
        float camera_near = 0.1f;
        float camera_far = 1000.0f;
        // 今のクリップ位置から前のフレームのクリップ位置へ（今の逆 VP x 前の VP）。既定（0）ならカメラの速度は 0。
        Matrix4x4 camera_reprojection{};

        // 被写界深度。深度は background_depth を読む。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> dof_gaussian_prefilter;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> dof_gaussian_blur_horizontal;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> dof_gaussian_blur_vertical;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> dof_gaussian_composite;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> dof_bokeh_prefilter;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> dof_bokeh_blur;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> dof_bokeh_postfilter;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> dof_bokeh_composite;
        std::array<DepthOfFieldStage, 4> dof_stages{};
        RenderGraph::TextureHandle dof_depth;
        std::array<uint32_t, 16> dof_constants{}; // 段に共通の cbuffer の値（先頭の 5 つは execute が入れる）

        // モーションブラー。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> motion_blur;
        RenderGraph::TextureHandle motion_blur_input;
        RenderGraph::TextureHandle motion_blur_depth;
        RenderGraph::TextureHandle motion_blur_motion; // 無効なら、カメラの動きだけ
        RenderGraph::TextureHandle motion_blur_output;
        std::array<uint32_t, 24> motion_blur_constants{};

        // パニーニ投影。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> panini_projection;
        RenderGraph::TextureHandle panini_input;
        RenderGraph::TextureHandle panini_output;
        std::array<uint32_t, 4> panini_constants{}; // 広がり x、広がり y、倍率、距離

      private:
        PostProcessViewState();
    };

    // フルスクリーンの三角形の PSO（頂点は VSMain、ピクセルは pixel_entry）。PostProcess の下のシェーダーから作る。
    [[nodiscard]] Result<std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState>> MakeFullscreenPipeline(
        RenderHardwareInterface::Device& device, const RenderHardwareInterface::RootSignature& root,
        RenderHardwareInterface::ShaderCompiler& compiler, const std::filesystem::path& directory, const char* file,
        RenderHardwareInterface::Format format, const char* pixel_entry = "PSMain");

    // 出力の形式に合う Final の符号化。Rgba8Unorm は sRGB、Rgb10A2Unorm は HDR10、Rgba16Float は
    // scRGB、ほか（Rgba8UnormSrgb）は線形のまま。
    [[nodiscard]] OutputEncoding GetOutputEncoding(RenderHardwareInterface::Format output_format) noexcept;
}
