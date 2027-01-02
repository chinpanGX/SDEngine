#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "RenderGraph/RenderGraphBuilder.h"
#include "RenderGraph/RenderGraphResources.h"
#include "RenderHardwareInterface/DescriptorIndexAllocator.h"
#include "RenderPipeline/EnvironmentCubeSchedule.h"
#include "RenderPipeline/GBuffer.h"
#include "RenderPipeline/Particles/ParticleMaterial.h"
#include "RenderPipeline/ReflectionProbeCapture.h"
#include "RenderPipeline/ScreenSpace/ContactShadowsPass.h"
#include "RenderPipeline/ScreenSpace/DepthPyramidPass.h"
#include "RenderPipeline/ScreenSpace/GtaoPass.h"
#include "RenderPipeline/ScreenSpace/SsrPass.h"
#include "RenderPipeline/Shadows/ShadowAtlas.h"
#include "RenderPipeline/Shadows/ShadowConstants.h"
#include "RenderPipeline/Shadows/ShadowSettings.h"
#include "RenderPipeline/SunState.h"

namespace SDEngine::RenderHardwareInterface
{
    class Buffer;
    class ComputePipelineState;
    class DescriptorHeap;
    class GraphicsPipelineState;
    class RootSignature;
    class Texture;
}

namespace SDEngine::RenderPipeline
{
    class AerialPerspectiveLut;
    class AtmosphereLuts;
    class ClusteredLightCuller;
    class ParticleRenderer;
    class UiRenderer;
    class SurfaceCache;
    struct SurfaceCacheGraphResources;

    // Deferred Lighting が出す項（FR-GI-04）。IndirectDiffuseOnly は間接拡散の項だけを出す（受け入れ条件 4 と、
    // GI デバッグパネル（FR-DBG-11）の GI Only）。DebugViewMode のライティングの表示があればそちらを優先する。
    enum class DeferredLightingMode : uint8_t
    {
        Full,
        IndirectDiffuseOnly,
    };

    // ライティングの前のパスが書く、グラフの外のリソースのハンドル。Render ごとに無効に戻し、書くパスが取り込む。
    // 書くパスを足さなかったグラフでは、無効のまま。
    struct LightingGraphInputs
    {
        // AtmosphereLuts::GetBuffers の数。
        static constexpr size_t ATMOSPHERE_LUT_COUNT = 7;
        // atmosphere_luts の中の、環境の SH9 の位置（AtmosphereLuts::GetBuffers の並び）。
        static constexpr size_t ENVIRONMENT_SH9 = 4;

        RenderGraph::TextureHandle cascade_shadow_map;
        RenderGraph::TextureHandle atlas_shadow_map;
        RenderGraph::BufferHandle clusters;
        std::array<RenderGraph::BufferHandle, ATMOSPHERE_LUT_COUNT> atmosphere_luts;
    };

    // 描く 1 回分（プリミティブ 1 つ）。物体の定数は、アップロードのリングの object_offset にある。
    struct DeferredDrawItem
    {
        RenderHardwareInterface::DescriptorIndex vertex_index = 0;
        // 前フレームの変形後の頂点（スキン無しや変形しないフレームは vertex_index と同じ）。
        RenderHardwareInterface::DescriptorIndex previous_vertex_index = 0;
        RenderHardwareInterface::DescriptorIndex index_index = 0;
        uint32_t index_count = 0;
        uint32_t object_offset = 0;
        bool double_sided = false;
    };

    // 影を割り当てるライト 1 つ分の、影を描くときのバイアスと位置。
    struct PunctualShadowBias
    {
        float depth_bias = 1.0f;
        float normal_bias = 1.0f;
        Float3 position;
    };

    // 透明の描画項目 1 つ分。sort_distance は、カメラから物体の中心までの距離で、大きいほど奥。order
    // は登録の順（同じ距離の ときの並びを保つ）。
    struct TransparentDrawItem
    {
        DeferredDrawItem draw;
        float sort_distance = 0.0f;
        uint32_t order = 0;
        // MToon の BLEND（renderQueueOffsetNumber が小さいほど先に描く。Lit は 0）。
        int32_t queue_offset = 0;
        bool toon = false;
        // MToon の transparentWithZWrite。
        bool depth_write = false;
        // 値があれば、粒の部品（draw.object_offset は部品の定数の場所、draw.index_count は 6 x 粒の数）。
        std::optional<ParticleBlendMode> particle_blend;
        // 光を受ける材質か。particle_blend に値があるときだけ見る。
        bool particle_lit = false;

        static constexpr uint32_t NO_UI_CANVAS = UINT32_MAX;
        // Canvas の Sort Order。小さいほど先に描く。メッシュと粒は 0。
        int32_t sorting_order = 0;
        // UiRenderer::DrawWorldCanvas に渡す Canvas の番号。メッシュと粒は NO_UI_CANVAS。
        // 値があれば、draw は使わない。
        uint32_t ui_canvas = NO_UI_CANVAS;
    };

    // DeferredRenderer が持ち、パスの execute が、ポインタで読む（execute のキャプチャを PassFunction
    // の上限に収めるため）。Render ごとに、draws とリングの場所を書き換える。
    struct DeferredPassData
    {
        RenderHardwareInterface::DescriptorHeap* heap = nullptr;
        std::unique_ptr<RenderHardwareInterface::RootSignature> root;
        // 添字は double_sided。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> prepass[2];
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> gbuffer[2];
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> lighting;
        // 透明（Forward+、Premultiplied Alpha）。添字は double_sided。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> transparent[2];
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> toon[2];
        // MToon のアウトライン（パス 10）。前面カリング、深度 Greater で書く。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> toon_outline;
        // MToon（OPAQUE と MASK）の Depth Prepass。ステンシルに 1 を書く。添字は double_sided。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> toon_prepass[2];
        // MToon の BLEND（Transparent のパス）。添字は [double_sided][transparentWithZWrite]。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> toon_transparent[2][2];
        // 影を描く（深度だけ）。
        // 添字は ShadowDepthBiasLevel。段ごとにラスタライザの深度バイアスが違う。
        std::array<std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState>, SHADOW_DEPTH_BIAS_LEVELS>
            shadow_caster;
        // クラスタごとのライトリストを作る（パス 7）。出力のバッファも持つ。
        std::unique_ptr<ClusteredLightCuller> cluster_culler;

        // 影のテクスチャ（Directional の CSM の配列と、Point と Spot のアトラス）。Create で作る。
        std::unique_ptr<RenderHardwareInterface::Texture> cascade_shadow_map;
        std::unique_ptr<RenderHardwareInterface::Texture> atlas_shadow_map;
        LightingGraphInputs graph_inputs;
        ShadowSettings shadow_settings;
        ShadowAtlas shadow_atlas;
        // 影を割り当てるライトの作業用（容量は使い回す）。punctual_biases は PunctualLightGpu の並びの番号ごとの
        // (深度, 法線) バイアス。
        std::vector<ShadowAtlasLightInput> shadow_inputs;
        std::vector<PunctualShadowBias> punctual_biases;
        // Directional の深度バイアスと法線バイアス、カスケードごとの 1 テクセルのワールドの大きさ（影を描く側が使う）。
        Float2 directional_bias = {1.0f, 1.0f};
        float cascade_texel_size[MAX_SHADOW_CASCADES] = {};
        // リングの中の ShadowConstants の場所。cascade_count が 0 なら Directional の影を描かない。
        uint32_t shadow_offset = 0;
        uint32_t shadow_cascade_count = 0;
        // 影を描く不透明の描画項目の数と、タイルの数（shadow_atlas.tiles.size()）は、パスが読む。
        // デバッグ表示。debug_view_pso は debug_view の描画先（DEBUG_VIEW_FORMAT）へ、debug_present
        // は出力へ書く。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> debug_view_pso;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> debug_present;
        // Post / TAA の確認表示（ポストプロセスのあとに出力へ書く）。ヒストグラムは半透明で重ねる。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> motion_vector_debug;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> taa_rejection_debug;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> exposure_histogram_debug;
        // 出力を 1 色で塗る（Wireframe の背景）。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> background_fill;
        // 三角形の辺を描く（出力へ。深度は使わず、裏面も描く）。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> wireframe;

        // 空。大気の 3 つの LUT と、パラメータ（PackAtmosphereParameters の 32 float）の Upload バッファ。
        // atmosphere_params は Render ごとに書き、前に Record したものと違うときだけ LUT を作り直す。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> sky;
        std::unique_ptr<AtmosphereLuts> atmosphere_luts;
        // Reflection Probe。reflection_probe_data は Render ごとに scene から写す（先頭 4 つまで）。
        std::unique_ptr<ReflectionProbeCapture> reflection_probes;
        std::vector<ReflectionProbeData> reflection_probe_data;
        std::unique_ptr<RenderHardwareInterface::Buffer> atmosphere_buffer;
        std::array<float, 32> atmosphere_params = {};
        std::array<float, 32> atmosphere_uploaded = {};
        bool atmosphere_valid = false;
        // 環境キューブを面ごとに更新する。sun_moved は Render ごとに SunState から書く。
        SunState sun_state;
        EnvironmentCubeSchedule cube_schedule;
        bool sun_moved = false;
        bool cube_built = false;
        // 空気遠近。aerial_perspective_enabled は Render ごとに Volume から書く。false のときは
        // 2 つのパスを足さず、透明にも掛けない。
        std::unique_ptr<AerialPerspectiveLut> aerial_perspective_lut;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> aerial_perspective;
        bool aerial_perspective_enabled = false;

        // 粒のパイプラインの持ち主（DeferredRenderer が持つ）。
        ParticleRenderer* particle_renderer = nullptr;
        // 境目をぼかす粒が読む、不透明の深度の写し。Render ごとに決める。ぼかす粒が無ければ無効。
        RenderGraph::TextureHandle particle_depth;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> particle_depth_copy;
        // World Space の UI を描くもの（DeferredRenderer が持つ）。
        UiRenderer* ui_renderer = nullptr;

        std::vector<DeferredDrawItem> draws;
        // 透明の描画項目。奥から手前に並べてある（Render ごとに作り直し、容量は使い回す）。
        std::vector<TransparentDrawItem> transparent_draws;
        std::vector<DeferredDrawItem> toon_draws;
        // アウトラインを描く MToon（toon_draws のうち ShouldDrawOutline が true のもの）。
        std::vector<DeferredDrawItem> toon_outline_draws;
        RenderHardwareInterface::DescriptorIndex ring_index = 0;
        uint32_t frame_offset = 0;
        // リングの中の ClusterConstants と PunctualLightGpu の並びの場所、ライトの数、捨てた数を読み戻す枠。
        uint32_t cluster_constants_offset = 0;
        uint32_t punctual_lights_offset = 0;
        uint32_t punctual_light_count = 0;
        uint32_t cluster_slot = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        // 出力が sRGB の形式でないとき、Tonemap のパスが sRGB の符号化をする。
        bool encode_srgb = false;
        bool dither = false; // 描くカメラの Dithering
        // カメラの EV100（Render ごとに絞り・シャッター速度・ISO から求める）。露出の入力。
        float camera_ev100 = 0.0f;
        // 背景の色。fill_background が true なら、Sky のパスが、何も描かれていない画素（深度 0）を
        // background_color（リニア RGB。露出は掛けない。ポストプロセスは掛かる）で塗る。Render ごとに決める。
        bool fill_background = false;
        Float3 background_color = {0, 0, 0};
        // Deferred Lighting のシェーダへ渡すデバッグ表示（0 なし、1 ライティングのみ、2 CSM の分割、3
        // 間接拡散の項だけ、4 間接拡散の項だけで空を 0 にする測定用）。
        uint32_t lighting_debug = 0;
        // Deferred Lighting のシェーダへ渡す環境の強さ（RenderScene の
        // environment_intensity、reflection_intensity）。
        float environment_intensity = 1.0f;
        float reflection_intensity = 1.0f;
        // Toon のシェーダへ渡すデバッグ表示（ToonDebugViewMode の値。0 なし）。
        uint32_t toon_debug_view = 0;

        // GBuffer のパスの setup が作り、Deferred Lighting のパスが読む。
        GBufferTargets targets;
        RenderGraph::TextureHandle scene_color;
        // デバッグ表示のパスが作る、線形の値の描画先（DebugViewMode が None のときは無効）。
        RenderGraph::TextureHandle debug_view;
        // SCGI のキャッシュ。無ければ SurfaceCacheGI の機能は何も足さない。
        SurfaceCache* surface_cache = nullptr;
        // surface_cache のバッファを、今のグラフに取り込んだハンドル。surface_cache を入れる側が一緒に入れる。
        const SurfaceCacheGraphResources* surface_cache_resources = nullptr;
        // SCGI の放射照度（Upsample の出力。フル解像度）。無効なら Deferred Lighting は SH9 の拡散を使う。Render
        // ごとに決める。
        RenderGraph::TextureHandle scgi_irradiance;

        // 画面空間の効果（深度のピラミッドと GTAO）の PSO。execute がポインタで読むので、resources もここに置く。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> depth_pyramid;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> gtao;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> gtao_upsample;
        DepthPyramidResources depth_pyramid_resources;
        GtaoResources gtao_resources;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> ssr;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> ssr_composite;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> ssr_history_copy;
        SsrResources ssr_resources;
        // SSR の execute がポインタで読むので、Render ごとにここへ書く。
        SsrInputs ssr_inputs;
        // GTAO のパスが作るフル解像度の AO（Screen Space Ambient Occlusion が無効なら無効）。Render ごとに決める。
        RenderGraph::TextureHandle ambient_occlusion;
        // 画面空間の反射（"SSR"）。作らなかったフレームは無効なハンドル。
        RenderGraph::TextureHandle screen_space_reflection;
        // 直接光に AO を掛ける割合（Screen Space Ambient Occlusion の direct_lighting_strength）。
        float ao_direct_lighting_strength = 0.0f;
        // Contact Shadows（FR-RND-09）の PSO とマスク。マスクは Contact Shadows が無効なフレームは無効なハンドル。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> contact_shadows;
        ContactShadowsResources contact_shadows_resources;
        RenderGraph::TextureHandle contact_shadows_mask;
        // Contact Shadows の opacity（Directional の影に掛ける強さ）。
        float contact_shadows_opacity = 0.0f;
        // トゥーンに画面空間の AO と反射を掛けるか（Render Pipeline Asset の設定）。
        bool toon_receive_ssao = false;
        bool toon_receive_ssr = false;
    };

    // 大気の LUT と環境光を読むパスの setup で呼ぶ。LUT は UAV のまま読むので、状態は変えない。
    inline void ReadAtmosphereLuts(RenderGraph::RenderGraphBuilder& builder, const DeferredPassData& data)
    {
        for (const RenderGraph::BufferHandle handle : data.graph_inputs.atmosphere_luts)
        {
            if (handle.IsValid())
            {
                builder.Read(handle, RenderGraph::Access::UnorderedAccess);
            }
        }
    }

    // ライトを計算するパス（影、クラスタのライトリスト、環境光を読む）の setup で呼ぶ。宣言しないと、別のキューの
    // パスになったときに、書くパスを待たない。
    inline void ReadLightingInputs(RenderGraph::RenderGraphBuilder& builder, const DeferredPassData& data)
    {
        const LightingGraphInputs& inputs = data.graph_inputs;
        // 影は、ピクセルとピクセル以外の両方のシェーダが読める状態にする（ShaderRead はピクセルだけ）。
        if (inputs.cascade_shadow_map.IsValid())
        {
            builder.Read(inputs.cascade_shadow_map, RenderGraph::Access::ComputeShaderRead);
        }
        if (inputs.atlas_shadow_map.IsValid())
        {
            builder.Read(inputs.atlas_shadow_map, RenderGraph::Access::ComputeShaderRead);
        }
        if (inputs.clusters.IsValid())
        {
            builder.Read(inputs.clusters, RenderGraph::Access::ComputeShaderRead);
        }
        ReadAtmosphereLuts(builder, data);
    }
}
