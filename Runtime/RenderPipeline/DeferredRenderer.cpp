#include "pch.h"

#include "RenderPipeline/Skinning/SkinningPass.h"
#include "RenderPipeline/DeferredRenderer.h"

#include <array>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <numbers>

#include "Core/Assert.h"
#include "Core/AutoRegistry.h"
#include "Core/Log.h"
#include "Core/PhysicalCamera.h"
#include "Core/ResourceDirectory.h"
#include "RenderGraph/GpuTimer.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/GpuMarkers.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RaytracingSupport.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderHardwareInterface/UploadRingBuffer.h"
#include "RenderPipeline/AerialPerspectiveLut.h"
#include "RenderPipeline/AtmosphereLuts.h"
#include "RenderPipeline/AtmosphereParameters.h"
#include "RenderPipeline/Debug/PostTaaDebugPasses.h"
#include "RenderPipeline/Debug/PostTaaDebugSettings.h"
#include "RenderPipeline/Passes/AerialPerspectivePass.h"
#include "RenderPipeline/RaytracingScene.h"
#include "RenderPipeline/ScreenSpace/ContactShadows.h"
#include "RenderPipeline/ScreenSpace/ScreenSpaceAmbientOcclusion.h"
#include "RenderPipeline/ScreenSpace/ScreenSpaceReflection.h"
#include "RenderPipeline/Volume/Overrides/AerialPerspective.h"
#include "RenderPipeline/Exposure.h"
#include "RenderPipeline/FrameConstants.h"
#include "RenderPipeline/Toon/MToonObjectConstants.h"
#include "Shaders/MToonOutline.h"
#include "RenderPipeline/Toon/ToonAlpha.h"
#include "RenderPipeline/Toon/ToonDebugView.h"
#include "RenderPipeline/Toon/ToonLightInput.h"
#include "RenderPipeline/Toon/ToonRenderFeature.h"
#include "RenderPipeline/LitMaterial.h"
#include "RenderPipeline/Passes/ClusteredLightCullingPass.h"
#include "RenderPipeline/Passes/DeferredLightingPass.h"
#include "RenderPipeline/Passes/DepthPrepass.h"
#include "RenderPipeline/Passes/GBufferPass.h"
#include "RenderPipeline/Passes/DebugViewPass.h"
#include "RenderPipeline/Passes/ShadowMapPass.h"
#include "RenderPipeline/PostProcess/Overrides/Bloom.h"
#include "RenderPipeline/PostProcess/Overrides/ColorLookup.h"
#include "RenderPipeline/PostProcess/Overrides/FilmGrain.h"
#include "RenderPipeline/PostProcess/FinalPass.h"
#include "RenderPipeline/PostProcess/LookupTextures.h"
#include "RenderPipeline/PostProcess/Overrides/Tonemapping.h"
#include "RenderPipeline/PostProcess/PostProcessPass.h"
#include "RenderPipeline/ViewRenderState.h"
#include "RenderPipeline/Volume/VolumeStack.h"
#include "RenderPipeline/Passes/SkyPass.h"
#include "RenderPipeline/Passes/TransparentPass.h"
#include "RenderPipeline/Toon/MToonObjectConstants.h"
#include "RenderPipeline/RenderFeature.h"
#include "RenderPipeline/Passes/WireframePass.h"
#include "RenderPipeline/PunctualLights.h"
#include "RenderPipeline/Shadows/CascadedShadowMap.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheFeature.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheGlobalIllumination.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheSettings.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheResolver.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheDebugPanel.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheStatistics.h"
#include "RenderPipeline/Passes/SurfaceCacheDebugViewPass.h"
#include "RenderPipeline/Shadows/ShadowConstants.h"
#include "RenderPipeline/TemporalAA/JitterSequence.h"
#include "RenderPipeline/TemporalAA/TemporalHistory.h"

namespace SDEngine
{
    template class SDENGINE_API AutoRegistry<RenderPipeline::RenderFeatureEntry>;
}

namespace SDEngine::RenderPipeline
{
    namespace
    {
        // FilmGrainLookup の 0〜9 に対応する、同梱のノイズのファイル名（Runtime/Resources/PostProcess/FilmGrain/）。
        constexpr std::array<const char*, 10> GRAIN_FILE_NAMES = {
            "Thin1.png",   "Thin2.png",   "Medium1.png", "Medium2.png", "Medium3.png",
            "Medium4.png", "Medium5.png", "Medium6.png", "Large01.png", "Large02.png"};

        // 引けなかったとき LoadTexture は白を返す。白を掛けると一様に変わるので、0（掛けない）にする。
        uint32_t LoadOptionalTexture(MaterialCache& materials, const AssetRef& reference, bool srgb)
        {
            const uint32_t index = materials.LoadTexture(reference, srgb);
            return index == materials.GetWhiteTextureIndex() ? 0 : index;
        }

        // Color Lookup のテクスチャを引く。条件に合わない LUT は警告を 1 回だけ出して掛けない。
        void PrepareColorLookup(const VolumeStack& stack, MaterialCache& materials, PostProcessViewState& state)
        {
            state.lookup_index = 0;
            if (!stack.IsActive<ColorLookup>())
            {
                state.lookup_warned = false;
                return;
            }
            const ColorLookup& lookup = stack.Get<ColorLookup>();
            const uint32_t index = LoadOptionalTexture(materials, lookup.texture.value, false);
            const auto info = materials.GetTextureInfo(lookup.texture.value);
            if (index == 0 || !info || !IsValidLookupTexture(*info))
            {
                if (!state.lookup_warned)
                {
                    state.lookup_warned = true;
                    LogWarning("PostProcess", "Color Lookup のテクスチャが使えない（線形、mip なし、幅 = 高さの 2 乗の "
                                              "PNG が要る）。掛けない");
                }
                return;
            }
            state.lookup_warned = false;
            state.lookup_index = index;
            state.lookup_size = info->height;
            state.lookup_contribution = lookup.contribution.value;
        }

        // Bloom の Dirt と Film Grain のテクスチャの SRV の番号を、state に入れる。0 なら掛けない。
        void PrepareLensTextures(const VolumeStack& stack, MaterialCache& materials, PostProcessViewState& state,
                                 uint32_t frame)
        {
            state.frame = frame;
            state.dirt_index = 0;
            state.grain_index = 0;
            PrepareColorLookup(stack, materials, state);
            if (stack.IsActive<Bloom>())
            {
                const Bloom& bloom = stack.Get<Bloom>();
                if (bloom.dirt_intensity.value > 0.0f && !(bloom.dirt_texture.value == AssetRef{}))
                {
                    state.dirt_index = LoadOptionalTexture(materials, bloom.dirt_texture.value, true);
                }
            }
            if (!stack.IsActive<FilmGrain>())
            {
                return;
            }
            const FilmGrain& grain = stack.Get<FilmGrain>();
            if (grain.type.value == FilmGrainLookup::Custom)
            {
                state.grain_index = LoadOptionalTexture(materials, grain.texture.value, false);
                return;
            }
            const auto index = static_cast<size_t>(grain.type.value);
            if (index >= state.grain_lookup_srv.size())
            {
                return;
            }
            if (!state.grain_lookup_loaded[index])
            {
                state.grain_lookup_loaded[index] = true;
                const auto directory = GetResourceDirectory();
                if (!directory.empty())
                {
                    state.grain_lookup_srv[index] = materials.LoadResourceTexture(
                        directory / "PostProcess" / "FilmGrain" / GRAIN_FILE_NAMES[index]);
                }
            }
            state.grain_index = state.grain_lookup_srv[index];
        }

        namespace Rhi = RenderHardwareInterface;

        template <typename T> Result<T> Report(Result<T> result, std::string_view what)
        {
            if (!result)
            {
                LogError(std::format("{}: 0x{:08X}", what, static_cast<uint32_t>(result.error())));
            }
            return result;
        }

        struct ShaderPair
        {
            Rhi::ShaderBinary vertex;
            Rhi::ShaderBinary pixel;
        };

        Result<ShaderPair> CompilePair(Rhi::ShaderCompiler& compiler, const std::filesystem::path& directory,
                                       const char* file, const char* vertex_entry = "VSMain",
                                       const char* pixel_entry = "PSMain")
        {
            auto vertex = compiler.Compile(directory / file, vertex_entry, Rhi::ShaderStage::Vertex);
            auto pixel = compiler.Compile(directory / file, pixel_entry, Rhi::ShaderStage::Pixel);
            if (!vertex || !pixel)
            {
                LogError(vertex ? pixel.error().message : vertex.error().message);
                return std::unexpected(E_FAIL);
            }
            return ShaderPair{.vertex = std::move(*vertex), .pixel = std::move(*pixel)};
        }

        // 拡散項に合わせて、Deferred Lighting と Transparent のシェーダをコンパイルする（FR-RND-09）。Burley は、ソース
        // の先頭に DIFFUSE_MODEL_BURLEY の定義を足す（#line で、エラーの行の番号はファイルのまま）。
        Result<ShaderPair> CompileLitPair(Rhi::ShaderCompiler& compiler, const std::filesystem::path& directory,
                                          const char* file, const char* vertex_entry, DiffuseModel diffuse_model)
        {
            if (diffuse_model == DiffuseModel::Lambert)
            {
                return CompilePair(compiler, directory, file, vertex_entry);
            }
            const std::filesystem::path path = directory / file;
            std::ifstream stream(path, std::ios::binary);
            if (!stream)
            {
                LogError(std::format("シェーダを開けない: {}", path.string()));
                return std::unexpected(E_FAIL);
            }
            const std::string source =
                "#define DIFFUSE_MODEL_BURLEY 1\n#line 1\n" + std::string(std::istreambuf_iterator<char>(stream), {});
            auto vertex = compiler.CompileSource(source, vertex_entry, Rhi::ShaderStage::Vertex, path);
            auto pixel = compiler.CompileSource(source, "PSMain", Rhi::ShaderStage::Pixel, path);
            if (!vertex || !pixel)
            {
                LogError(vertex ? pixel.error().message : vertex.error().message);
                return std::unexpected(E_FAIL);
            }
            return ShaderPair{.vertex = std::move(*vertex), .pixel = std::move(*pixel)};
        }

        // Deferred Lighting と Transparent（片面と両面）の PSO を作る。Create と SetDiffuseModel で使う。
        Result<void> CreateLitPipelines(Rhi::Device& device, DeferredPassData& data, Rhi::ShaderCompiler& compiler,
                                        const std::filesystem::path& directory, DiffuseModel diffuse_model)
        {
            const auto lighting = CompileLitPair(compiler, directory, "DeferredLighting.hlsl", "VSMain", diffuse_model);
            const auto transparent =
                CompileLitPair(compiler, directory, "Transparent.hlsl", "TransparentVS", diffuse_model);
            if (!lighting || !transparent)
            {
                return std::unexpected(E_FAIL);
            }
            // フルスクリーンの三角形は、裏表を見ない。
            Rhi::GraphicsPipelineOptions fullscreen_options;
            fullscreen_options.double_sided = true;
            auto lighting_pso =
                Report(Rhi::GraphicsPipelineState::Create(device, *data.root, lighting->vertex, lighting->pixel,
                                                          SCENE_COLOR_FORMAT, fullscreen_options),
                       "Deferred Lighting の PSO を作れない");
            if (!lighting_pso)
            {
                return std::unexpected(lighting_pso.error());
            }
            std::array<std::unique_ptr<Rhi::GraphicsPipelineState>, 2> transparent_psos;
            for (uint32_t double_sided = 0; double_sided < 2; ++double_sided)
            {
                // 透明: 深度は読むだけ（書かない）。Premultiplied Alpha。
                Rhi::GraphicsPipelineOptions transparent_options;
                transparent_options.depth_format = DEPTH_FORMAT;
                transparent_options.depth_write = false;
                transparent_options.double_sided = double_sided != 0;
                transparent_options.premultiplied_alpha = true;
                auto transparent_pso = Report(
                    Rhi::GraphicsPipelineState::Create(device, *data.root, transparent->vertex, transparent->pixel,
                                                       SCENE_COLOR_FORMAT, transparent_options),
                    "Transparent の PSO を作れない");
                if (!transparent_pso)
                {
                    return std::unexpected(transparent_pso.error());
                }
                transparent_psos[double_sided] = std::move(*transparent_pso);
            }
            data.lighting = std::move(*lighting_pso);
            data.transparent[0] = std::move(transparent_psos[0]);
            data.transparent[1] = std::move(transparent_psos[1]);
            return {};
        }
    }

    Result<void> DeferredRenderer::SetDiffuseModel(Rhi::Device& device, DiffuseModel model)
    {
        if (model == this->diffuse_model)
        {
            return {};
        }
        const auto directory = Report(Rhi::GetShaderDirectory(), "シェーダの場所を取得できない");
        if (!directory)
        {
            return std::unexpected(directory.error());
        }
        // 使っている PSO を差し替えるので、GPU の完了を待つ。
        if (const auto idle = this->frames.WaitIdle(); !idle)
        {
            return std::unexpected(idle.error());
        }
        Rhi::ShaderCompiler compiler;
        if (const auto created = CreateLitPipelines(device, this->data, compiler, *directory, model); !created)
        {
            return created;
        }
        this->diffuse_model = model;
        return {};
    }

    struct DeferredRenderer::CaptureState
    {
        RenderGraph::RenderGraph graph;
        std::unique_ptr<RenderGraph::TransientResourcePool> pool;
        std::unique_ptr<RenderGraph::GpuTimer> timer;
        Rhi::GpuMarkers markers;
        std::unique_ptr<Rhi::Texture> depth;
        std::unique_ptr<Rhi::Texture> output;
    };

    DeferredRenderer::DeferredRenderer(Rhi::DescriptorHeap& heap_, Rhi::FrameResources& frames_)
        : heap(heap_), frames(frames_)
    {
        this->data.heap = &heap_;
    }

    Result<void> DeferredRenderer::SetShadowSettings(Rhi::Device& device, const ShadowSettings& shadow_settings)
    {
        DeferredPassData& d = this->data;
        const bool recreate = shadow_settings.resolution != d.shadow_settings.resolution ||
                              shadow_settings.cascade_count != d.shadow_settings.cascade_count;
        if (recreate)
        {
            if (const auto idle = this->frames.WaitIdle(); !idle)
            {
                return std::unexpected(idle.error());
            }
            auto cascade_map =
                Report(Rhi::Texture::CreateShadowMap(device, shadow_settings.resolution, shadow_settings.resolution,
                                                     shadow_settings.cascade_count),
                       "カスケードの影のテクスチャを作れない");
            if (!cascade_map)
            {
                return std::unexpected(cascade_map.error());
            }
            if (!Report((*cascade_map)->CreateSrv(this->heap), "カスケードの影の SRV を作れない"))
            {
                return std::unexpected(E_FAIL);
            }
            // GPU は待ったあとなので、古い番号はすぐ返せる。
            this->heap.FreeResourceIndex(d.cascade_shadow_map->GetSrvIndex(), 0);
            d.cascade_shadow_map = std::move(*cascade_map);
        }
        d.shadow_settings = shadow_settings;
        return {};
    }

    Result<std::unique_ptr<DeferredRenderer>> DeferredRenderer::Create(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                                       Rhi::FrameResources& frames,
                                                                       Rhi::Format output_format,
                                                                       const ShadowSettings& shadow_settings)
    {
        // shortcut: HDR の形式では、Final のほかに出力へ書くパス（デバッグ表示、ワイヤーフレーム）は符号化しない,
        // HDR の出力でそれらを正しい明るさで出すときに、PQ と scRGB の符号化を足す。
        Check(output_format == Rhi::Format::Rgba8Unorm || output_format == Rhi::Format::Rgba8UnormSrgb ||
                  output_format == Rhi::Format::Rgb10A2Unorm || output_format == Rhi::Format::Rgba16Float,
              "出力は Rgba8Unorm、Rgba8UnormSrgb、Rgb10A2Unorm、Rgba16Float だけ");
        std::unique_ptr<DeferredRenderer> renderer(new DeferredRenderer(heap, frames));
        renderer->capture_device = &device;
        renderer->output_format = output_format;
        DeferredPassData& data = renderer->data;
        data.encode_srgb = output_format == Rhi::Format::Rgba8Unorm;
        data.shadow_settings = shadow_settings;

        const auto directory = Report(Rhi::GetShaderDirectory(), "シェーダの場所を取得できない");
        if (!directory)
        {
            return std::unexpected(directory.error());
        }
        Rhi::ShaderCompiler compiler;
        const auto prepass = CompilePair(compiler, *directory, "DepthPrepass.hlsl");
        const auto gbuffer = CompilePair(compiler, *directory, "GBuffer.hlsl");
        const auto toon = CompilePair(compiler, *directory, "MToon.hlsl", "MToonVS");
        const auto toon_prepass = CompilePair(compiler, *directory, "MToonDepth.hlsl", "MToonVS", "PSDepth");
        const auto toon_transparent = CompilePair(compiler, *directory, "MToon.hlsl", "MToonVS", "PSMainTransparent");
        const auto toon_outline = CompilePair(compiler, *directory, "MToonOutline.hlsl", "OutlineVS", "OutlinePS");
        const auto shadow_caster = CompilePair(compiler, *directory, "ShadowCaster.hlsl");
        const auto debug_view = CompilePair(compiler, *directory, "DebugView.hlsl");
        const auto debug_present = CompilePair(compiler, *directory, "DebugView.hlsl", "VSMain", "PSPresent");
        const auto background_fill = CompilePair(compiler, *directory, "DebugView.hlsl", "VSMain", "PSFill");
        const auto wireframe = CompilePair(compiler, *directory, "Wireframe.hlsl");
        const auto motion_vector_debug = CompilePair(compiler, *directory, "Debug/MotionVectors.hlsl");
        const auto taa_rejection_debug = CompilePair(compiler, *directory, "Debug/TaaHistoryRejection.hlsl");
        const auto exposure_histogram_debug = CompilePair(compiler, *directory, "Debug/ExposureHistogram.hlsl");
        if (!prepass || !gbuffer || !toon || !toon_prepass || !toon_transparent || !toon_outline || !shadow_caster ||
            !debug_view || !debug_present || !background_fill || !wireframe || !motion_vector_debug ||
            !taa_rejection_debug || !exposure_histogram_debug)
        {
            return std::unexpected(E_FAIL);
        }
        auto root = Report(Rhi::RootSignature::Create(device), "ルートシグネチャを作れない");
        if (!root)
        {
            return std::unexpected(root.error());
        }
        data.root = std::move(*root);

        for (int double_sided = 0; double_sided < 2; ++double_sided)
        {
            Rhi::GraphicsPipelineOptions prepass_options;
            prepass_options.depth_format = DEPTH_FORMAT;
            prepass_options.double_sided = double_sided != 0;
            // Lit は参照値 0 を書く（MToon の印 1 の前に Lit が来たら、印を消す）。
            prepass_options.stencil = Rhi::StencilMode::WriteReference;
            auto prepass_pso =
                Report(Rhi::GraphicsPipelineState::Create(device, *data.root, prepass->vertex, prepass->pixel,
                                                          std::span<const Rhi::Format>(), prepass_options),
                       "Depth Prepass の PSO を作れない");
            if (!prepass_pso)
            {
                return std::unexpected(prepass_pso.error());
            }
            data.prepass[double_sided] = std::move(*prepass_pso);

            Rhi::GraphicsPipelineOptions gbuffer_options;
            gbuffer_options.depth_format = DEPTH_FORMAT;
            gbuffer_options.depth_compare = Rhi::DepthCompare::Equal;
            gbuffer_options.depth_write = false;
            gbuffer_options.double_sided = double_sided != 0;
            const std::array<Rhi::Format, 5> gbuffer_formats = {GBUFFER0_FORMAT, GBUFFER1_FORMAT, GBUFFER2_FORMAT,
                                                                GBUFFER3_FORMAT, MOTION_VECTORS_FORMAT};
            auto gbuffer_pso =
                Report(Rhi::GraphicsPipelineState::Create(device, *data.root, gbuffer->vertex, gbuffer->pixel,
                                                          gbuffer_formats, gbuffer_options),
                       "GBuffer の PSO を作れない");
            if (!gbuffer_pso)
            {
                return std::unexpected(gbuffer_pso.error());
            }
            data.gbuffer[double_sided] = std::move(*gbuffer_pso);

            // MToon の Depth Prepass（OPAQUE と MASK）。深度を書き、ステンシルに 1 を書く。
            Rhi::GraphicsPipelineOptions toon_prepass_options;
            toon_prepass_options.depth_format = DEPTH_FORMAT;
            toon_prepass_options.double_sided = double_sided != 0;
            toon_prepass_options.stencil = Rhi::StencilMode::WriteReference;
            auto toon_prepass_pso =
                Report(Rhi::GraphicsPipelineState::Create(device, *data.root, toon_prepass->vertex, toon_prepass->pixel,
                                                          std::span<const Rhi::Format>(), toon_prepass_options),
                       "MToon の Depth Prepass の PSO を作れない");
            if (!toon_prepass_pso)
            {
                return std::unexpected(toon_prepass_pso.error());
            }
            data.toon_prepass[double_sided] = std::move(*toon_prepass_pso);

            // MToon の Toon Forward（パス 9）: 深度は EQUAL で書かない。Scene Color と Motion Vectors に書く。
            Rhi::GraphicsPipelineOptions toon_options;
            toon_options.depth_format = DEPTH_FORMAT;
            toon_options.depth_compare = Rhi::DepthCompare::Equal;
            toon_options.depth_write = false;
            toon_options.double_sided = double_sided != 0;
            const std::array<Rhi::Format, 2> toon_formats = {SCENE_COLOR_FORMAT, MOTION_VECTORS_FORMAT};
            auto toon_pso = Report(Rhi::GraphicsPipelineState::Create(device, *data.root, toon->vertex, toon->pixel,
                                                                      toon_formats, toon_options),
                                   "MToon の PSO を作れない");
            if (!toon_pso)
            {
                return std::unexpected(toon_pso.error());
            }
            data.toon[double_sided] = std::move(*toon_pso);

            if (double_sided == 0)
            {
                // MToon のアウトライン（パス 10）: 表面を捨て、裏面を深度 Greater で書く。
                Rhi::GraphicsPipelineOptions outline_options;
                outline_options.depth_format = DEPTH_FORMAT;
                outline_options.depth_compare = Rhi::DepthCompare::Greater;
                outline_options.depth_write = true;
                outline_options.cull_front = true;
                auto outline_pso =
                    Report(Rhi::GraphicsPipelineState::Create(device, *data.root, toon_outline->vertex,
                                                              toon_outline->pixel, toon_formats, outline_options),
                           "MToon のアウトラインの PSO を作れない");
                if (!outline_pso)
                {
                    return std::unexpected(outline_pso.error());
                }
                data.toon_outline = std::move(*outline_pso);
            }

            // MToon の BLEND（パス 13）。Premultiplied Alpha。transparentWithZWrite で深度を書く PSO を選ぶ。
            for (int z_write = 0; z_write < 2; ++z_write)
            {
                Rhi::GraphicsPipelineOptions toon_blend_options;
                toon_blend_options.depth_format = DEPTH_FORMAT;
                toon_blend_options.depth_write = z_write != 0;
                toon_blend_options.double_sided = double_sided != 0;
                toon_blend_options.premultiplied_alpha = true;
                auto toon_blend_pso = Report(
                    Rhi::GraphicsPipelineState::Create(device, *data.root, toon_transparent->vertex,
                                                       toon_transparent->pixel, SCENE_COLOR_FORMAT, toon_blend_options),
                    "MToon の Transparent の PSO を作れない");
                if (!toon_blend_pso)
                {
                    return std::unexpected(toon_blend_pso.error());
                }
                data.toon_transparent[double_sided][z_write] = std::move(*toon_blend_pso);
            }
        }

        // 影の深度（D32_FLOAT）。Depth Bias は PSO のラスタライザの深度バイアスで掛ける（Normal Bias は
        // ShadowCaster.hlsl）。 ライトごとの値に合わせて選べるように、段ごとに PSO
        // を作る。薄い面も落とすように、裏面も描く。Reverse-Z なので、 奥へずらすには負の値。
        for (uint32_t level = 0; level < SHADOW_DEPTH_BIAS_LEVELS; ++level)
        {
            const float bias = static_cast<float>(level) * SHADOW_DEPTH_BIAS_STEP;
            Rhi::GraphicsPipelineOptions caster_options;
            caster_options.depth_format = Rhi::Format::D32Float;
            caster_options.double_sided = true;
            caster_options.depth_bias = -static_cast<int32_t>(bias * static_cast<float>(SHADOW_DEPTH_BIAS_UNITS));
            caster_options.slope_scaled_depth_bias = -bias * SHADOW_SLOPE_BIAS_PER_UNIT;
            auto caster_pso = Report(Rhi::GraphicsPipelineState::Create(device, *data.root, shadow_caster->vertex,
                                                                        shadow_caster->pixel,
                                                                        std::span<const Rhi::Format>(), caster_options),
                                     "影の PSO を作れない");
            if (!caster_pso)
            {
                return std::unexpected(caster_pso.error());
            }
            data.shadow_caster[level] = std::move(*caster_pso);
        }

        auto cascade_map =
            Report(Rhi::Texture::CreateShadowMap(device, data.shadow_settings.resolution,
                                                 data.shadow_settings.resolution, data.shadow_settings.cascade_count),
                   "カスケードの影のテクスチャを作れない");
        auto atlas_map = Report(Rhi::Texture::CreateShadowMap(device, SHADOW_ATLAS_SIZE, SHADOW_ATLAS_SIZE, 1),
                                "影のアトラスを作れない");
        if (!cascade_map || !atlas_map)
        {
            return std::unexpected(E_FAIL);
        }
        data.cascade_shadow_map = std::move(*cascade_map);
        data.atlas_shadow_map = std::move(*atlas_map);
        if (!Report(data.cascade_shadow_map->CreateSrv(heap), "カスケードの影の SRV を作れない") ||
            !Report(data.atlas_shadow_map->CreateSrv(heap), "影のアトラスの SRV を作れない"))
        {
            return std::unexpected(E_FAIL);
        }

        // Deferred Lighting と Transparent は、拡散項を変えたときに作り直すので、SetDiffuseModel と同じ関数で作る。
        if (const auto lit = CreateLitPipelines(device, data, compiler, *directory, renderer->diffuse_model); !lit)
        {
            return std::unexpected(lit.error());
        }
        // フルスクリーンの三角形は、裏表を見ない。
        Rhi::GraphicsPipelineOptions fullscreen_options;
        fullscreen_options.double_sided = true;

        auto post_state =
            Report(PostProcessViewState::Create(device, heap, *data.root, compiler, *directory, output_format),
                   "PostProcess の準備ができない");
        if (!post_state)
        {
            return std::unexpected(post_state.error());
        }
        renderer->post_state = std::move(*post_state);
        renderer->post_state->output_encoding = GetOutputEncoding(output_format);
        // Volume が渡されないときの既定: 従来の見た目を保つ PBR Neutral。
        renderer->default_volume = std::make_unique<VolumeStack>();
        static_cast<Tonemapping&>(
            renderer->default_volume->GetComponent(VolumeComponentRegistry::Get().FindRequired(typeid(Tonemapping))))
            .mode.value = TonemappingMode::PbrNeutral;
        const auto sky = CompilePair(compiler, *directory, "Sky.hlsl");
        if (!sky)
        {
            return std::unexpected(E_FAIL);
        }
        auto sky_pso = Report(Rhi::GraphicsPipelineState::Create(device, *data.root, sky->vertex, sky->pixel,
                                                                 SCENE_COLOR_FORMAT, fullscreen_options),
                              "Sky の PSO を作れない");
        if (!sky_pso)
        {
            return std::unexpected(sky_pso.error());
        }
        data.sky = std::move(*sky_pso);
        auto luts =
            Report(AtmosphereLuts::Create(device, heap, *data.root, compiler, *directory), "大気の LUT を作れない");
        if (!luts)
        {
            return std::unexpected(luts.error());
        }
        data.atmosphere_luts = std::move(*luts);
        // 空気遠近。LUT と、不透明へ重ねる PSO（Premultiplied Alpha）。
        auto aerial_lut = Report(AerialPerspectiveLut::Create(device, heap, *data.root, compiler, *directory),
                                 "空気遠近の LUT を作れない");
        if (!aerial_lut)
        {
            return std::unexpected(aerial_lut.error());
        }
        data.aerial_perspective_lut = std::move(*aerial_lut);
        const auto aerial = CompilePair(compiler, *directory, "AerialPerspective.hlsl");
        if (!aerial)
        {
            return std::unexpected(E_FAIL);
        }
        auto aerial_options = fullscreen_options;
        aerial_options.premultiplied_alpha = true;
        auto aerial_pso = Report(Rhi::GraphicsPipelineState::Create(device, *data.root, aerial->vertex, aerial->pixel,
                                                                    SCENE_COLOR_FORMAT, aerial_options),
                                 "空気遠近の PSO を作れない");
        if (!aerial_pso)
        {
            return std::unexpected(aerial_pso.error());
        }
        data.aerial_perspective = std::move(*aerial_pso);
        auto depth_pyramid_pso = Report(CreateDepthPyramidPipeline(device, *data.root, compiler, *directory),
                                        "深度のピラミッドの PSO を作れない");
        auto gtao_pso = Report(CreateGtaoPipeline(device, *data.root, compiler, *directory), "GTAO の PSO を作れない");
        auto gtao_upsample_pso = Report(CreateGtaoUpsamplePipeline(device, *data.root, compiler, *directory),
                                        "GTAO の upsample の PSO を作れない");
        auto ssr_pso = Report(CreateSsrPipeline(device, *data.root, compiler, *directory), "SSR の PSO を作れない");
        auto ssr_composite_pso =
            Report(CreateSsrCompositePipeline(device, *data.root, compiler, *directory), "SSR の合成の PSO を作れない");
        auto ssr_history_copy_pso = Report(CreateSsrHistoryCopyPipeline(device, *data.root, compiler, *directory),
                                           "SSR の履歴のコピーの PSO を作れない");
        auto contact_shadows_pso = Report(CreateContactShadowsPipeline(device, *data.root, compiler, *directory),
                                          "Contact Shadows の PSO を作れない");
        if (!depth_pyramid_pso || !gtao_pso || !gtao_upsample_pso || !ssr_pso || !ssr_composite_pso ||
            !ssr_history_copy_pso || !contact_shadows_pso)
        {
            return std::unexpected(E_FAIL);
        }
        data.contact_shadows = std::move(*contact_shadows_pso);
        data.contact_shadows_resources = {data.heap, data.root.get(), data.contact_shadows.get()};
        data.depth_pyramid = std::move(*depth_pyramid_pso);
        data.gtao = std::move(*gtao_pso);
        data.gtao_upsample = std::move(*gtao_upsample_pso);
        data.ssr = std::move(*ssr_pso);
        data.ssr_composite = std::move(*ssr_composite_pso);
        data.ssr_history_copy = std::move(*ssr_history_copy_pso);
        data.depth_pyramid_resources = {data.heap, data.root.get(), data.depth_pyramid.get()};
        data.gtao_resources = {data.heap, data.root.get(), data.gtao.get(), data.gtao_upsample.get(), &device};
        data.ssr_resources = {data.heap, data.root.get(), data.ssr.get(), data.ssr_composite.get(),
                              data.ssr_history_copy.get()};
        auto probes = Report(ReflectionProbeCapture::Create(device, heap, *data.root, compiler, *directory),
                             "Reflection Probe のキャプチャを作れない");
        if (!probes)
        {
            return std::unexpected(probes.error());
        }
        data.reflection_probes = std::move(*probes);
        auto atmosphere_buffer = Report(
            Rhi::Buffer::Create(
                device, {.size_bytes = sizeof(data.atmosphere_params), .heap = Rhi::BufferHeap::Upload, .stride = 16}),
            "大気のパラメータのバッファを作れない");
        if (!atmosphere_buffer || !Report((*atmosphere_buffer)->CreateSrv(heap), "大気のパラメータの SRV を作れない"))
        {
            return std::unexpected(E_FAIL);
        }
        data.atmosphere_buffer = std::move(*atmosphere_buffer);

        auto culler = Report(ClusteredLightCuller::Create(device, heap, *data.root, frames.GetFrameCount()),
                             "Clustered Light Culling の準備ができない");
        if (!culler)
        {
            return std::unexpected(culler.error());
        }
        data.cluster_culler = std::move(*culler);
        auto skinning = Report(SkinningPass::Create(device, heap, frames, *data.root), "スキニングの準備ができない");
        if (!skinning)
        {
            return std::unexpected(skinning.error());
        }
        renderer->skinning = std::move(*skinning);
        renderer->frame_count = frames.GetFrameCount();
        // デバッグ表示と Wireframe。
        auto debug_view_pso =
            Report(Rhi::GraphicsPipelineState::Create(device, *data.root, debug_view->vertex, debug_view->pixel,
                                                      DEBUG_VIEW_FORMAT, fullscreen_options),
                   "デバッグ表示の PSO を作れない");
        if (!debug_view_pso)
        {
            return std::unexpected(debug_view_pso.error());
        }
        data.debug_view_pso = std::move(*debug_view_pso);
        auto debug_present_pso =
            Report(Rhi::GraphicsPipelineState::Create(device, *data.root, debug_present->vertex, debug_present->pixel,
                                                      output_format, fullscreen_options),
                   "デバッグ表示の出力の PSO を作れない");
        if (!debug_present_pso)
        {
            return std::unexpected(debug_present_pso.error());
        }
        data.debug_present = std::move(*debug_present_pso);
        // Post / TAA の確認表示。ヒストグラムは出力に半透明で重ねる。
        auto histogram_options = fullscreen_options;
        histogram_options.alpha_blend = true;
        auto motion_vector_debug_pso =
            Report(Rhi::GraphicsPipelineState::Create(device, *data.root, motion_vector_debug->vertex,
                                                      motion_vector_debug->pixel, output_format, fullscreen_options),
                   "Motion Vectors の表示の PSO を作れない");
        auto taa_rejection_debug_pso =
            Report(Rhi::GraphicsPipelineState::Create(device, *data.root, taa_rejection_debug->vertex,
                                                      taa_rejection_debug->pixel, output_format, fullscreen_options),
                   "TAA の棄却の表示の PSO を作れない");
        auto exposure_histogram_debug_pso = Report(
            Rhi::GraphicsPipelineState::Create(device, *data.root, exposure_histogram_debug->vertex,
                                               exposure_histogram_debug->pixel, output_format, histogram_options),
            "露出のヒストグラムの PSO を作れない");
        if (!motion_vector_debug_pso || !taa_rejection_debug_pso || !exposure_histogram_debug_pso)
        {
            return std::unexpected(E_FAIL);
        }
        data.motion_vector_debug = std::move(*motion_vector_debug_pso);
        data.taa_rejection_debug = std::move(*taa_rejection_debug_pso);
        data.exposure_histogram_debug = std::move(*exposure_histogram_debug_pso);
        auto background_fill_pso =
            Report(Rhi::GraphicsPipelineState::Create(device, *data.root, background_fill->vertex,
                                                      background_fill->pixel, output_format, fullscreen_options),
                   "背景の塗りつぶしの PSO を作れない");
        if (!background_fill_pso)
        {
            return std::unexpected(background_fill_pso.error());
        }
        data.background_fill = std::move(*background_fill_pso);
        Rhi::GraphicsPipelineOptions wireframe_options;
        wireframe_options.double_sided = true;
        wireframe_options.fill_mode = Rhi::FillMode::Wireframe;
        auto wireframe_pso =
            Report(Rhi::GraphicsPipelineState::Create(device, *data.root, wireframe->vertex, wireframe->pixel,
                                                      output_format, wireframe_options),
                   "Wireframe の PSO を作れない");
        if (!wireframe_pso)
        {
            return std::unexpected(wireframe_pso.error());
        }
        data.wireframe = std::move(*wireframe_pso);

        const auto ring_srv = Report(frames.GetUploadRing().GetOrCreateSrv(heap), "リングの SRV を作れない");
        if (!ring_srv)
        {
            return std::unexpected(ring_srv.error());
        }
        data.ring_index = *ring_srv;
        return renderer;
    }

    Float3 DeferredRenderer::SunTransmittance(const RenderScene& scene)
    {
        if (!scene.sun || scene.uniform_environment)
        {
            return {1, 1, 1};
        }
        return ComputeSunTransmittance(MakeAtmosphereParameters(PhysicallyBasedSky{}, scene.sun->to_light, {1, 1, 1}));
    }

    std::array<float, 32> DeferredRenderer::ComputeAtmosphereParams(const RenderScene& scene)
    {
        // Volume の解決はまだ renderer に無いので、PhysicallyBasedSky の既定値を使う。太陽が無いときは、光の色
        // 0（空は暗い）。
        const PhysicallyBasedSky sky;
        const Float3 sun_direction = scene.sun ? scene.sun->to_light : Float3{0, 1, 0};
        const Float3 sun_color =
            scene.sun ? Float3{scene.sun->color.x * scene.sun->intensity, scene.sun->color.y * scene.sun->intensity,
                               scene.sun->color.z * scene.sun->intensity}
                      : Float3{0, 0, 0};
        AtmosphereParameters atmosphere = MakeAtmosphereParameters(sky, sun_direction, sun_color);
        if (scene.uniform_environment)
        {
            atmosphere.sun_color = *scene.uniform_environment;
            atmosphere.uniform_environment = true;
        }
        return PackAtmosphereParameters(atmosphere);
    }

    Result<void> DeferredRenderer::CaptureReflectionProbes(Rhi::CommandList& commands, const RenderScene& scene,
                                                           std::span<const GpuModel> models, MaterialCache& materials)
    {
        DeferredPassData& d = this->data;
        const std::array<float, 32> atmosphere = ComputeAtmosphereParams(scene);
        const std::span<const ReflectionProbeData> probes(
            scene.reflection_probes.data(), std::min<size_t>(scene.reflection_probes.size(), MAX_REFLECTION_PROBES));
        // 撮り直しが要らないときは、何も作らず何も積まない。
        if (!d.reflection_probes->BeginCapture(commands, probes, atmosphere))
        {
            return {};
        }
        constexpr uint32_t SIZE = EnvironmentSizes::CUBE;
        if (!this->capture)
        {
            auto state = std::make_unique<CaptureState>();
            // 1 回の撮影を 1 フレームとして測る。区画の数は FrameResources と同じ（GpuTimer.h）。
            auto pool = RenderGraph::TransientResourcePool::Create(*this->capture_device, this->heap);
            auto timer = RenderGraph::GpuTimer::Create(*this->capture_device, this->frame_count);
            const std::array<float, 4> clear = {0.0f, 0.0f, 0.0f, 1.0f};
            auto depth = Rhi::Texture::CreateDepthStencil(*this->capture_device, SIZE, SIZE);
            auto output =
                Rhi::Texture::CreateRenderTarget(*this->capture_device, SIZE, SIZE, this->output_format, clear);
            if (!pool || !timer || !depth || !output)
            {
                LogError("Reflection Probe のキャプチャのリソースを作れない");
                return std::unexpected(!pool    ? pool.error()
                                       : !timer ? timer.error()
                                       : !depth ? depth.error()
                                                : output.error());
            }
            state->pool = std::move(*pool);
            state->timer = std::move(*timer);
            state->depth = std::move(*depth);
            state->output = std::move(*output);
            // 作ったままの描画先は、使う前にクリアで中身を決める。
            commands.ClearRenderTarget(*state->output, {0.0f, 0.0f, 0.0f, 1.0f});
            this->capture = std::move(state);
        }
        CaptureState& state = *this->capture;
        // 面ごとの向きと上。Sh9.hlsli の CubeTexelDirection と同じ（面 0 から 5: +X -X +Y -Y +Z -Z）。
        struct Face
        {
            Float3 forward;
            Float3 up;
        };
        static constexpr Face FACES[6] = {{{1, 0, 0}, {0, 1, 0}},  {{-1, 0, 0}, {0, 1, 0}}, {{0, 1, 0}, {0, 0, -1}},
                                          {{0, -1, 0}, {0, 0, 1}}, {{0, 0, 1}, {0, 1, 0}},  {{0, 0, -1}, {0, 1, 0}}};
        // 撮影の Render は、捨てた数の読み戻しの枠（render_counter）を回すので、メインの Render のために戻す。
        const uint32_t saved_counter = this->render_counter;
        ReflectionProbeCapture* const capture_target = d.reflection_probes.get();
        const Rhi::RootSignature* const root = d.root.get();
        Rhi::DescriptorHeap* const heap_pointer = &this->heap;
        if (const auto begun = state.timer->BeginFrame(commands); !begun)
        {
            LogError("Reflection Probe の GPU タイマーを始められない");
            this->render_counter = saved_counter;
            return std::unexpected(begun.error());
        }
        for (uint32_t probe = 0; probe < probes.size(); ++probe)
        {
            const Float3 eye = probes[probe].capture_position;
            for (uint32_t face = 0; face < 6; ++face)
            {
                state.graph.Reset();
                // 撮影は変わったときだけなので、キューを分ける得が無い。全パスを Graphics に固定する。
                state.graph.SetAsyncComputeEnabled(false);
                const RenderGraph::TextureHandle output =
                    state.graph.ImportTexture("Probe Output", {.width = SIZE,
                                                               .height = SIZE,
                                                               .format = this->output_format,
                                                               .initial_state = Rhi::ResourceState::RenderTarget,
                                                               .final_state = Rhi::ResourceState::RenderTarget});
                state.graph.SetImportedTexture(output, *state.output);
                RenderView view;
                const Float3 target = {eye.x + FACES[face].forward.x, eye.y + FACES[face].forward.y,
                                       eye.z + FACES[face].forward.z};
                view.camera = Camera::LookAt(eye, target, FACES[face].up);
                view.camera->fov_y = 1.5707963f;
                view.width = SIZE;
                view.height = SIZE;
                view.depth = state.depth.get();
                // 撮る値は露出を掛けない輝度（使う側の Deferred Lighting がプリエクスポージャを掛ける）。
                // 面ごとの Post がメインのビューの露出のバッファを書くと、次の面とメインのフレームの係数が狂う。
                view.skip_exposure_and_post = true;
                this->Render(state.graph, scene, view, models, materials, output);
                const RenderGraph::TextureHandle scene_color = this->GetSceneColor();
                state.graph.AddPass(
                    "Probe Face Copy",
                    [scene_color](RenderGraph::RenderGraphBuilder& builder) {
                        builder.Read(scene_color, RenderGraph::Access::ComputeShaderRead);
                        builder.AllowPassCulling(false);
                    },
                    [=](RenderGraph::RenderGraphContext& context) {
                        context.GetCommandList().SetDescriptorHeaps(*heap_pointer);
                        capture_target->CopyFace(context.GetCommandList(), *root, probe, face,
                                                 context.GetSrvIndex(scene_color));
                    });
                state.graph.Compile();
                state.markers.ClearRecords();
                const auto executed = state.graph.Execute(*state.pool, commands, state.markers, *state.timer);
                if (!executed)
                {
                    LogError("Reflection Probe の面を描けない");
                    this->render_counter = saved_counter;
                    return std::unexpected(executed.error());
                }
            }
            commands.SetDescriptorHeaps(this->heap);
            state.timer->BeginPass(commands, "Probe Prefilter");
            capture_target->Prefilter(commands, *root, probe);
            state.timer->EndPass(commands);
        }
        state.timer->EndFrame(commands);
        this->render_counter = saved_counter;
        return {};
    }

    std::vector<RenderGraph::PassTiming> DeferredRenderer::CollectCaptureTimings()
    {
        std::vector<RenderGraph::PassTiming> sums;
        if (!this->capture || !this->capture->timer->CollectLatest())
        {
            return sums;
        }
        // 面ごとに同じ名前のパスが並ぶので、名前ごとに足す。
        for (const RenderGraph::PassTiming& timing : this->capture->timer->GetPassTimings())
        {
            const auto found = std::ranges::find(sums, timing.name, &RenderGraph::PassTiming::name);
            if (found == sums.end())
            {
                sums.push_back(timing);
            }
            else
            {
                found->milliseconds += timing.milliseconds;
            }
        }
        return sums;
    }

    DeferredRenderer::~DeferredRenderer() = default;

    void DeferredRenderer::PrepareDraws(const RenderScene& scene, const RenderView& view,
                                        std::span<const GpuModel> models, MaterialCache& materials,
                                        bool keep_ssr_history)
    {
        DeferredPassData& d = this->data;
        d.draws.clear();
        d.transparent_draws.clear();
        d.toon_draws.clear();
        d.toon_outline_draws.clear();
        d.punctual_light_count = 0;
        d.shadow_cascade_count = 0;
        d.shadow_atlas.tiles.clear();
        d.shadow_atlas.lights.clear();
        if (!view.camera)
        {
            return;
        }

        this->toon_list.Build(scene);
        uint32_t primitive_total = 0;
        for (const RenderMeshItem& item : scene.meshes)
        {
            if (item.model < models.size() && item.mesh < models[item.model].meshes.size())
            {
                const auto count = static_cast<uint32_t>(models[item.model].meshes[item.mesh].primitives.size());
                primitive_total += count;
            }
        }
        // MToon の物体の定数は、ObjectConstants MTOON_OBJECT_SLOTS 個分（MToonObjectConstants）。Lit の分は 1 個で
        // 数えてあるので、MToon の項目は残りを足す。
        primitive_total += static_cast<uint32_t>(this->toon_list.Entries().size()) * (MTOON_OBJECT_SLOTS - 1);
        const uint64_t size = sizeof(FrameConstants) + static_cast<uint64_t>(primitive_total) * sizeof(ObjectConstants);
        const auto allocation = this->frames.GetUploadRing().Allocate(size);
        Check(allocation.has_value(), "フレームの定数をリングから取れない");
        Check(allocation->offset + size <= UINT32_MAX, "リングのオフセットが 32 ビットに入らない");
        std::byte* const base = allocation->data.data();
        const auto base_offset = static_cast<uint32_t>(allocation->offset);

        const float aspect = static_cast<float>(view.width) / static_cast<float>(view.height);
        FrameConstants frame = {};
        frame.view_projection = view.camera->GetViewProjectionMatrix(aspect);
        frame.previous_view_projection = view.previous_camera.value_or(*view.camera).GetViewProjectionMatrix(aspect);
        frame.inverse_view_projection = Invert(frame.view_projection);
        // TAA のときだけ、ラスタライズの位置にジッタを掛ける。ほかは view_projection と同じ。
        frame.jittered_view_projection = frame.view_projection;
        // PP を通らないビューには掛けない（ジッタだけが残るため）。履歴を作れなければ TAA なしで描く。
        this->active_post->taa_inputs = {};
        // 被写界深度、モーションブラー、パニーニ投影が使うカメラの値。
        this->active_post->camera_fov_y = view.camera->fov_y;
        this->active_post->camera_near = view.camera->near_plane;
        this->active_post->camera_far = view.camera->far_plane;
        this->active_post->camera_reprojection =
            Multiply(frame.inverse_view_projection, frame.previous_view_projection);
        // アップスケールするときは、履歴を出力の大きさで作り、ジッタを常に掛ける（TAAU が TAA の代わりをする）。
        this->active_post->upscale_input_width = view.IsUpscaling() ? view.width : 0;
        this->active_post->upscale_input_height = view.IsUpscaling() ? view.height : 0;
        if ((view.anti_aliasing == AntiAliasingMode::TemporalAntiAliasing || view.IsUpscaling()) &&
            view.temporal_history != nullptr && !view.skip_exposure_and_post &&
            Report(EnsureTemporalHistory(*this->active_post->device, this->heap, this->frames, *view.temporal_history,
                                         view.IsUpscaling() ? view.output_width : view.width,
                                         view.IsUpscaling() ? view.output_height : view.height),
                   "TAA の履歴を作れない"))
        {
            // 前のカメラが無い（最初のフレームかカメラの切り替え）と、履歴の位置が求まらないので捨てる。
            // None から TAA に戻したフレームも、SSR History Copy が書いた履歴（透明の前の色）なので捨てる。
            if (!view.previous_camera || view.temporal_history->ssr_copy)
            {
                view.temporal_history->valid = false;
            }
            view.temporal_history->ssr_copy = false;
            this->active_post->taa_inputs.history = view.temporal_history;
            // Freeze Jitter のときは 0 にする（TAA は掛け続ける。ジッタが原因のちらつきかを切り分ける）。
            // アップスケールするときだけ列を長くする（出力の 1 画素に落ちるサンプルが、面積の比だけ減るため）。
            const uint32_t jitter_sequence_length =
                view.IsUpscaling()
                    ? GetUpscaleJitterSequenceLength(view.width, view.height, view.output_width, view.output_height)
                    : JITTER_SEQUENCE_LENGTH;
            frame.jitter = GetPostTaaDebugSettings().freeze_jitter
                               ? Float2{0.0f, 0.0f}
                               : GetHaltonJitter(view.temporal_history->frame_index, jitter_sequence_length);
            this->active_post->upscale_jitter = frame.jitter;
            frame.jittered_view_projection =
                Multiply(view.camera->GetViewMatrix(),
                         ApplyJitter(view.camera->GetProjectionMatrix(aspect), frame.jitter, view.width, view.height));
        }
        else if (view.temporal_history != nullptr && keep_ssr_history && !view.skip_exposure_and_post &&
                 Report(EnsureTemporalHistory(*this->active_post->device, this->heap, this->frames,
                                              *view.temporal_history, view.width, view.height),
                        "SSR の履歴を作れない"))
        {
            // TAA でなくても、SSR が前のフレームの色を拾えるように、履歴を Render の SSR History Copy で書く。
            if (!view.previous_camera)
            {
                view.temporal_history->valid = false;
            }
        }
        else if (view.temporal_history != nullptr)
        {
            // TAA なしで描いたフレームの間に、履歴は古くなる。None から TAA に戻したフレームで使わない。
            view.temporal_history->valid = false;
        }
        frame.camera_position = view.camera->position;
        frame.sampler_index = Rhi::LINEAR_WRAP_SAMPLER_INDEX;
        // 0 なら、シェーダはプリエクスポージャを掛けない（Exposure.hlsli の GetPreExposure）。
        frame.exposure_buffer_index =
            view.skip_exposure_and_post ? 0u : this->active_post->exposure_state->GetSrvIndex();
        frame.screen = {static_cast<float>(view.width), static_cast<float>(view.height),
                        1.0f / static_cast<float>(view.width), 1.0f / static_cast<float>(view.height)};
        // 最初の Directional の光だけを使う。光が無いときは、光なし（色 0）。MToon にも同じ光を渡す。
        MToonLight toon_light = {};
        toon_light.direction = {0.0f, 1.0f, 0.0f};
        for (const RenderLight& light : scene.lights)
        {
            if (light.type == RenderLightType::Directional)
            {
                toon_light = ToonLightInput::Make(light, light.to_light, 1.0f, 1.0f);
                frame.to_light = light.to_light;
                const Float3 transmittance = SunTransmittance(scene); // 地平線の下では 0
                frame.light_radiance = {light.color.x * light.intensity * transmittance.x,
                                        light.color.y * light.intensity * transmittance.y,
                                        light.color.z * light.intensity * transmittance.z};
                break;
            }
        }
        std::memcpy(base, &frame, sizeof(frame));
        d.frame_offset = base_offset;
        d.atmosphere_params = ComputeAtmosphereParams(scene);
        {
            // 太陽が動いたか（空のキューブの更新の契機）。一様な環境のときは、その放射輝度。
            const Float3 radiance = scene.uniform_environment ? *scene.uniform_environment
                                    : scene.sun               ? Float3{scene.sun->color.x * scene.sun->intensity,
                                                                       scene.sun->color.y * scene.sun->intensity,
                                                                       scene.sun->color.z * scene.sun->intensity}
                                                              : Float3{0, 0, 0};
            d.sun_moved = d.sun_state.Update(scene.sun ? scene.sun->to_light : Float3{0, 1, 0}, radiance,
                                             scene.uniform_environment.has_value(), scene.sun.has_value());
        }
        d.environment_intensity = scene.environment_intensity;
        d.reflection_intensity = scene.reflection_intensity;

        d.reflection_probe_data.assign(
            scene.reflection_probes.begin(),
            scene.reflection_probes.begin() +
                static_cast<std::ptrdiff_t>(std::min<size_t>(scene.reflection_probes.size(), MAX_REFLECTION_PROBES)));
        d.reflection_probes->Update(d.reflection_probe_data);

        const uint32_t white = materials.GetWhiteTextureIndex();
        uint32_t object_count = 0;
        for (uint32_t item_index = 0; item_index < scene.meshes.size(); ++item_index)
        {
            const RenderMeshItem& item = scene.meshes[item_index];
            // まだ GPU に載せていないモデル（meshes が空）の項目は描かない。
            if (item.model >= models.size() || item.mesh >= models[item.model].meshes.size())
            {
                continue;
            }
            const GpuModel& model = models[item.model];
            uint32_t primitive_index = 0;
            for (const GpuPrimitive& primitive : model.meshes[item.mesh].primitives)
            {
                const RenderMaterialRef* reference = primitive_index < item.material_count
                                                         ? &scene.materials[item.material_first + primitive_index]
                                                         : nullptr;
                ++primitive_index;

                // VRM（MToon）のマテリアルは、Lit の描画項目に入れず、Toon の Forward+ で描く（下の ToonDrawList の
                // loop）。
                if (reference != nullptr && reference->mtoon)
                {
                    continue;
                }

                LitMaterialGpu converted;
                const LitMaterialGpu* material = nullptr;
                if (reference != nullptr && reference->asset.guid != Guid{})
                {
                    material = materials.Find(reference->asset);
                }
                else
                {
                    // モデルのマテリアル。指したモデルをまだ載せていないときは、プリミティブが持つもの。
                    const GpuModel* material_model = &model;
                    const GpuMaterial* gpu_material = &model.materials[primitive.material];
                    if (reference != nullptr && reference->model != NO_MODEL)
                    {
                        Check(reference->model < models.size(), "描画項目のマテリアルのモデルの番号が表の外");
                        if (reference->material < models[reference->model].materials.size())
                        {
                            material_model = &models[reference->model];
                            gpu_material = &material_model->materials[reference->material];
                        }
                    }
                    converted = MakeLitMaterial(*gpu_material, *material_model, white);
                    material = &converted;
                }
                if (material == nullptr)
                {
                    continue;
                }

                ObjectConstants object = {};
                StoreAffineColumns(item.world, object.world_column0, object.world_column1, object.world_column2);
                StoreAffineColumns(item.previous_world, object.previous_world_column0, object.previous_world_column1,
                                   object.previous_world_column2);
                object.base_color = material->base_color;
                object.emission_color = material->emission_color;
                object.metallic = material->metallic;
                object.smoothness = material->smoothness;
                object.occlusion_strength = material->occlusion_strength;
                object.alpha_cutoff = material->alpha_cutoff;
                object.base_texture = material->base_texture;
                object.metallic_gloss_texture = material->metallic_gloss_texture;
                object.occlusion_texture = material->occlusion_texture;
                object.emission_texture = material->emission_texture;
                object.flags = (material->has_metallic_gloss_map ? OBJECT_FLAG_METALLIC_GLOSS_MAP : 0) |
                               (material->has_normal_map ? OBJECT_FLAG_NORMAL_MAP : 0);
                object.normal_texture = material->normal_texture;
                object.normal_scale = material->normal_scale;
                Check(object_count < primitive_total, "物体の定数の数が、数えた数を超えた");
                const uint64_t object_offset =
                    sizeof(FrameConstants) + uint64_t{object_count} * sizeof(ObjectConstants);
                std::memcpy(base + object_offset, &object, sizeof(object));
                ++object_count;

                // スキンのあるメッシュは、変形後の頂点のバッファを読む。
                Rhi::DescriptorIndex vertex_srv = primitive.vertices->GetSrvIndex();
                static_cast<void>(this->skinning->FindDeformed(item_index, primitive_index - 1, vertex_srv));
                const DeferredDrawItem draw = {.vertex_index = vertex_srv,
                                               .previous_vertex_index = vertex_srv,
                                               .index_index = primitive.indices->GetSrvIndex(),
                                               .index_count = primitive.index_count,
                                               .object_offset = base_offset + static_cast<uint32_t>(object_offset),
                                               .double_sided = material->double_sided};
                if (material->transparent)
                {
                    // 物体の中心（ワールド行列の移動）のカメラからの距離。
                    const float dx = item.world.m[3][0] - view.camera->position.x;
                    const float dy = item.world.m[3][1] - view.camera->position.y;
                    const float dz = item.world.m[3][2] - view.camera->position.z;
                    d.transparent_draws.push_back({.draw = draw,
                                                   .sort_distance = std::sqrt(dx * dx + dy * dy + dz * dz),
                                                   .order = static_cast<uint32_t>(d.transparent_draws.size())});
                }
                else
                {
                    d.draws.push_back(draw);
                }
            }
        }
        // MToon の描画項目。ToonDrawList の項目ごとに、物体の定数（光と環境光の倍率を含む）を書く。MToon のマテリアルの
        // 番号が表の外のものは描かない。
        for (const ToonDrawList::Entry& entry : this->toon_list.Entries())
        {
            const RenderMeshItem& item = scene.meshes[entry.mesh_item];
            if (item.model >= models.size() || item.mesh >= models[item.model].meshes.size())
            {
                continue;
            }
            const GpuModel& model = models[item.model];
            const uint32_t primitive_index = entry.material_slot - item.material_first;
            if (primitive_index >= model.meshes[item.mesh].primitives.size())
            {
                continue;
            }
            const GpuPrimitive& primitive = model.meshes[item.mesh].primitives[primitive_index];
            const RenderMaterialRef& reference = scene.materials[entry.material_slot];
            const GpuModel& toon_model =
                reference.model != NO_MODEL && reference.model < models.size() ? models[reference.model] : model;
            const uint32_t toon_index = reference.model != NO_MODEL ? reference.material : primitive.material;
            if (toon_index >= toon_model.mtoon_materials.size())
            {
                continue;
            }
            const MToonMaterialGpu& toon_material = toon_model.mtoon_materials[toon_index];
            const MToonObjectConstants toon_object = MakeMToonObjectConstants(
                toon_material, item.world, item.previous_world, 1.0f, toon_light, scene.environment_intensity);
            const uint64_t toon_offset = sizeof(FrameConstants) + uint64_t{object_count} * sizeof(ObjectConstants);
            Check(object_count + MTOON_OBJECT_SLOTS <= primitive_total, "MToon の物体の定数が、数えた数を超えた");
            std::memcpy(base + toon_offset, &toon_object, sizeof(toon_object));
            object_count += MTOON_OBJECT_SLOTS;
            Rhi::DescriptorIndex toon_vertex_srv = primitive.vertices->GetSrvIndex();
            static_cast<void>(this->skinning->FindDeformed(entry.mesh_item, primitive_index, toon_vertex_srv));
            // 前フレームの変形後の頂点。スキン無しは今と同じ（モーションベクトルの式を変えない）。
            Rhi::DescriptorIndex toon_previous_vertex_srv = toon_vertex_srv;
            static_cast<void>(
                this->skinning->FindPreviousDeformed(entry.mesh_item, primitive_index, toon_previous_vertex_srv));
            const DeferredDrawItem toon_draw = {.vertex_index = toon_vertex_srv,
                                                .previous_vertex_index = toon_previous_vertex_srv,
                                                .index_index = primitive.indices->GetSrvIndex(),
                                                .index_count = primitive.index_count,
                                                .object_offset = base_offset + static_cast<uint32_t>(toon_offset),
                                                .double_sided = toon_material.double_sided};
            const Asset::AlphaMode alpha_mode = toon_material.blend        ? Asset::AlphaMode::Blend
                                                : toon_material.alpha_mask ? Asset::AlphaMode::Mask
                                                                           : Asset::AlphaMode::Opaque;
            const ToonAlphaState alpha_state =
                ResolveToonAlphaState({.alpha_mode = alpha_mode,
                                       .alpha_cutoff = toon_material.alpha_cutoff,
                                       .transparent_with_z_write = toon_material.transparent_with_z_write,
                                       .render_queue_offset_number = toon_material.render_queue_offset});
            if (alpha_state.pass == ToonPass::Transparent)
            {
                // BLEND は Depth Prepass に入れず、Transparent のパスで、renderQueueOffsetNumber、距離の順に描く。
                const float dx = item.world.m[3][0] - view.camera->position.x;
                const float dy = item.world.m[3][1] - view.camera->position.y;
                const float dz = item.world.m[3][2] - view.camera->position.z;
                d.transparent_draws.push_back({.draw = toon_draw,
                                               .sort_distance = std::sqrt(dx * dx + dy * dy + dz * dz),
                                               .order = static_cast<uint32_t>(d.transparent_draws.size()),
                                               .queue_offset = alpha_state.queue_offset,
                                               .toon = true,
                                               .depth_write = alpha_state.depth_write});
            }
            else
            {
                d.toon_draws.push_back(toon_draw);
                if (ShouldDrawOutline(toon_material.outline_width_mode, alpha_mode))
                {
                    d.toon_outline_draws.push_back(toon_draw);
                }
            }
        }
        SortTransparentBackToFront(d.transparent_draws);

        // Point と Spot（クラスタードライト）。ClusterConstants のあとに、PunctualLightGpu の並びを書く。
        uint32_t punctual_total = 0;
        for (const RenderLight& light : scene.lights)
        {
            if (light.type != RenderLightType::Directional)
            {
                ++punctual_total;
            }
        }
        punctual_total = std::min(punctual_total, MAX_PUNCTUAL_LIGHTS);
        const uint64_t cluster_size = sizeof(ClusterConstants) + uint64_t{punctual_total} * sizeof(PunctualLightGpu);
        const auto cluster_allocation = this->frames.GetUploadRing().Allocate(cluster_size);
        Check(cluster_allocation.has_value(), "クラスタの定数とライトをリングから取れない");
        Check(cluster_allocation->offset + cluster_size <= UINT32_MAX, "リングのオフセットが 32 ビットに入らない");
        std::byte* const cluster_base = cluster_allocation->data.data();
        auto* const lights_out = reinterpret_cast<PunctualLightGpu*>(cluster_base + sizeof(ClusterConstants));
        d.punctual_light_count = PackPunctualLights(scene, std::span<PunctualLightGpu>(lights_out, punctual_total));
        ClusterConstants cluster = {};
        cluster.view = view.camera->GetViewMatrix();
        cluster.tan_half_fov_y = std::tan(view.camera->fov_y * 0.5f);
        cluster.aspect = static_cast<float>(view.width) / static_cast<float>(view.height);
        cluster.near_plane = view.camera->near_plane;
        cluster.far_plane = view.camera->far_plane;
        cluster.light_count = d.punctual_light_count;
        cluster.screen_width = view.width;
        cluster.screen_height = view.height;
        std::memcpy(cluster_base, &cluster, sizeof(cluster));
        d.cluster_constants_offset = static_cast<uint32_t>(cluster_allocation->offset);
        d.punctual_lights_offset = d.cluster_constants_offset + static_cast<uint32_t>(sizeof(ClusterConstants));

        this->PrepareShadows(scene, view, aspect, std::span<PunctualLightGpu>(lights_out, punctual_total));
    }

    void DeferredRenderer::PrepareShadows(const RenderScene& scene, const RenderView& view, float aspect,
                                          std::span<PunctualLightGpu> punctual_lights)
    {
        DeferredPassData& d = this->data;
        ShadowConstants constants = {};
        constants.cascade_srv = d.cascade_shadow_map->GetSrvIndex();
        constants.atlas_srv = d.atlas_shadow_map->GetSrvIndex();
        constants.comparison_sampler = Rhi::SHADOW_COMPARISON_SAMPLER_INDEX;
        constants.atlas_inverse_size = 1.0f / static_cast<float>(SHADOW_ATLAS_SIZE);
        constants.directional_filter = static_cast<uint32_t>(d.shadow_settings.directional_filter);
        constants.directional_pcf_radius = d.shadow_settings.directional_pcf_radius;
        constants.pcss_tan_angular_diameter =
            std::tan(d.shadow_settings.pcss_angular_diameter_degrees * (std::numbers::pi_v<float> / 180.0f));

        // Directional: フレームの定数と同じ、最初の Directional の光。
        for (const RenderLight& light : scene.lights)
        {
            if (light.type != RenderLightType::Directional)
            {
                continue;
            }
            const Float3 transmittance = SunTransmittance(scene);
            // 透過率が 0 のライト（地平線の下の太陽）は影を描かない
            if (light.cast_shadows && (transmittance.x > 0.0f || transmittance.y > 0.0f || transmittance.z > 0.0f))
            {
                const CascadedShadowSetup setup =
                    ComputeCascadedShadowSetup(*view.camera, aspect, light.to_light, d.shadow_settings);
                d.shadow_cascade_count = setup.cascade_count;
                constants.cascade_count = setup.cascade_count;
                for (uint32_t index = 0; index < setup.cascade_count; ++index)
                {
                    constants.cascade_view_projection[index] = setup.cascades[index].view_projection;
                    constants.cascade_far[index] = setup.splits[index + 1];
                    constants.cascade_texel_size[index] = setup.cascades[index].texel_size;
                }
                const Matrix4x4 camera_view = view.camera->GetViewMatrix();
                constants.camera_forward_depth = {camera_view.m[0][2], camera_view.m[1][2], camera_view.m[2][2],
                                                  camera_view.m[3][2]};
                d.directional_bias = {light.depth_bias, light.normal_bias};
                for (uint32_t index = 0; index < MAX_SHADOW_CASCADES; ++index)
                {
                    d.cascade_texel_size[index] = constants.cascade_texel_size[index];
                }
            }
            break;
        }

        // Point と Spot: PackPunctualLights と同じ順で、影を持つものをアトラスに割り当てる。
        d.shadow_inputs.clear();
        d.punctual_biases.clear();
        uint32_t packed = 0;
        for (const RenderLight& light : scene.lights)
        {
            if (light.type == RenderLightType::Directional)
            {
                continue;
            }
            if (packed >= punctual_lights.size())
            {
                break;
            }
            d.punctual_biases.push_back({light.depth_bias, light.normal_bias, light.position});
            if (light.cast_shadows)
            {
                ShadowAtlasLightInput input;
                input.light_index = packed;
                input.is_point = light.type == RenderLightType::Point;
                input.position = light.position;
                input.spot_direction = {-light.to_light.x, -light.to_light.y, -light.to_light.z};
                input.spot_angle = light.spot_angle;
                input.range = light.range;
                d.shadow_inputs.push_back(input);
            }
            ++packed;
        }
        AllocateShadowAtlas(d.shadow_inputs, view.camera->position, d.shadow_settings, d.shadow_atlas);

        const uint64_t size = sizeof(ShadowConstants) + d.shadow_atlas.tiles.size() * sizeof(ShadowTileGpu);
        const auto allocation = this->frames.GetUploadRing().Allocate(size);
        Check(allocation.has_value(), "影の定数をリングから取れない");
        Check(allocation->offset + size <= UINT32_MAX, "リングのオフセットが 32 ビットに入らない");
        std::byte* const base = allocation->data.data();
        std::memcpy(base, &constants, sizeof(constants));
        const float inverse_size = 1.0f / static_cast<float>(SHADOW_ATLAS_SIZE);
        for (size_t index = 0; index < d.shadow_atlas.tiles.size(); ++index)
        {
            const ShadowAtlasTile& tile = d.shadow_atlas.tiles[index];
            ShadowTileGpu gpu = {};
            gpu.view_projection = tile.view_projection;
            gpu.uv_offset = {static_cast<float>(tile.x) * inverse_size, static_cast<float>(tile.y) * inverse_size};
            gpu.uv_size = static_cast<float>(tile.size) * inverse_size;
            gpu.texel_size_at_unit_distance = tile.texel_size_at_unit_distance;
            std::memcpy(base + sizeof(ShadowConstants) + index * sizeof(ShadowTileGpu), &gpu, sizeof(gpu));
        }
        for (const ShadowAtlasLight& light : d.shadow_atlas.lights)
        {
            punctual_lights[light.light_index].shadow_index = light.first_tile;
        }
        d.shadow_offset = static_cast<uint32_t>(allocation->offset);
    }

    void DeferredRenderer::Render(RenderGraph::RenderGraph& graph, const RenderScene& scene, const RenderView& view,
                                  std::span<const GpuModel> models, MaterialCache& materials,
                                  RenderGraph::TextureHandle output, const VolumeStack* volume_stack,
                                  ViewRenderState* view_state)
    {
        this->active_post = view_state != nullptr ? view_state->post_state.get() : this->post_state.get();
        // 後処理を飛ばしたフレームで、前のグラフのハンドルを返さないように消しておく。
        this->active_post->final_input = {};
        Check(view.depth != nullptr, "RenderView の深度が空");
        Check(view.depth->GetWidth() == view.width && view.depth->GetHeight() == view.height,
              "RenderView の大きさと深度の大きさが違う");
        if (!view.depth->HasSrv())
        {
            // 深度のテクスチャごとに 1 回。番号は、heap から取ったまま返さない（深度は、ほぼ起動から終了まで 1 枚）。
            const auto created = view.depth->CreateDepthSrv(this->heap);
            Check(created.has_value(), "深度の SRV を作れない");
        }

        DeferredPassData& d = this->data;
        d.scene_color = {};
        d.debug_view = {};
        d.targets = {};
        d.scgi_irradiance = {};
        d.width = view.width;
        d.height = view.height;
        // カメラが無い（Scene View など）ときは、既定の物理カメラの値で露出を決める。
        d.camera_ev100 = scene.camera
                             ? ComputeEv100(scene.camera->aperture, scene.camera->shutter_speed, scene.camera->iso)
                             : ComputeEv100(DEFAULT_CAMERA_APERTURE, DEFAULT_CAMERA_SHUTTER_SPEED, DEFAULT_CAMERA_ISO);
        d.dither = scene.camera && scene.camera->dithering;
        // 背景の色。値があれば、Final のパスが、何も描かれていない画素をこの色で塗る。
        const std::optional<Float3> background = ResolveBackgroundColor(scene);
        d.fill_background = background.has_value();
        d.background_color = background.value_or(Float3{0, 0, 0});
        this->skinning->Prepare(scene, models);
        const VolumeStack& screen_space_stack = volume_stack != nullptr ? *volume_stack : *default_volume;
        // アップスケール中は履歴が出力の大きさなので、SSR は履歴を使わない（shortcut:
        // 内部解像度の色を残すようにしたら使う）。
        const bool keep_ssr_history = view.anti_aliasing != AntiAliasingMode::TemporalAntiAliasing &&
                                      !view.IsUpscaling() && screen_space_stack.IsActive<ScreenSpaceReflection>();
        this->PrepareDraws(scene, view, models, materials, keep_ssr_history);
        // 捨てた数の読み戻しの枠。同じ枠は frame_count 回前の Render が使い、BeginFrame がその GPU の完了を待っている。
        d.cluster_slot = this->render_counter % this->frame_count;
        ++this->render_counter;
        d.cluster_culler->CollectSlot(d.cluster_slot);
        // ハンドルは、このグラフだけのもの。書くパスを足さない経路（デバッグ表示）で、前のグラフのものを使わない。
        d.graph_inputs = {};

        const RenderGraph::TextureHandle depth =
            graph.ImportTexture("Depth", {.width = view.width,
                                          .height = view.height,
                                          .format = DEPTH_FORMAT,
                                          .initial_state = Rhi::ResourceState::DepthWrite,
                                          .final_state = Rhi::ResourceState::DepthWrite});
        graph.SetImportedTexture(depth, *view.depth);

        this->skinning->AddPass(graph);
        AddDepthPrepass(graph, depth, d);
        if (!view.camera)
        {
            return;
        }
        if (view.draw_mode == DrawMode::Wireframe)
        {
            // 辺だけ。GBuffer 以降の Shaded のパスは登録しない（Scene View のクリア色の上に黒の線）。
            AddWireframePass(graph, output, true, d);
            return;
        }
        AddGBufferPass(graph, depth, d);
        d.toon_debug_view = static_cast<uint32_t>(GetToonDebugSettings().view);
        d.lighting_debug = view.debug_view_mode == DebugViewMode::LightingOnly                    ? 1u
                           : view.debug_view_mode == DebugViewMode::ShadowCascades                ? 2u
                           : this->lighting_mode == DeferredLightingMode::IndirectDiffuseOnly     ? 4u
                           : GetSurfaceCacheDebugSettings().view == SurfaceCacheDebugView::GiOnly ? 3u
                                                                                                  : 0u;
        // Motion Vectors と TAA の棄却は、通常の経路を通してから、ポストプロセスのあとに出力を上書きする。
        const bool post_taa_view = view.debug_view_mode == DebugViewMode::MotionVectors ||
                                   view.debug_view_mode == DebugViewMode::TaaHistoryRejection;
        d.ambient_occlusion = {};
        d.screen_space_reflection = {};
        d.ao_direct_lighting_strength = 0.0f;
        DepthPyramid pyramid; // SSR も読むので、ブロックの外に置く（作らなければ段の数は 0）
        // 画面空間の AO。SSAO か SSR が効いているときだけ深度のピラミッドを作り、AO は Deferred Lighting が読む。
        // Material の Ambient Occlusion の表示も GTAO と掛けるので、デバッグ表示の経路からも呼ぶ。
        // GTAO（compute のキュー）と、その結果を読む GTAO Upsample は、分けて足す。通常の経路は、あいだに graphics
        // のパスを足して、2 つのキューの仕事を重ねる。
        GtaoInputs gtao_inputs;
        RenderGraph::TextureHandle gtao_half;
        const auto add_gtao_compute = [&] {
            if (NeedsDepthPyramid(screen_space_stack))
            {
                pyramid = AddDepthPyramidPasses(graph, d.depth_pyramid_resources, d.targets.depth, d.width, d.height);
                if (screen_space_stack.IsActive<ScreenSpaceAmbientOcclusion>() && pyramid.level_count > 1)
                {
                    const auto& ssao = screen_space_stack.Get<ScreenSpaceAmbientOcclusion>();
                    gtao_inputs = {.ring_index = d.ring_index,
                                   .frame_offset = d.frame_offset,
                                   .depth = d.targets.depth,
                                   .half_depth = pyramid.levels[1],
                                   .gbuffer2 = d.targets.gbuffer[2],
                                   .width = d.width,
                                   .height = d.height,
                                   .toon_receive = d.toon_receive_ssao};
                    gtao_half = AddGtaoComputePass(graph, d.gtao_resources, gtao_inputs, ssao);
                    d.ao_direct_lighting_strength = ssao.direct_lighting_strength.value;
                }
            }
        };
        const auto add_gtao_upsample = [&] {
            d.ambient_occlusion = AddGtaoUpsamplePass(graph, d.gtao_resources, gtao_inputs, gtao_half);
        };
        if (view.debug_view_mode != DebugViewMode::None && !UsesExposureAndTonemap(view.debug_view_mode) &&
            !post_taa_view)
        {
            // Deferred Lighting から Tonemap までの代わり。露出もトーンマップも通さない（Material の表示）。
            // ライティングのみと CSM の分割は、下の通常の経路で Deferred Lighting
            // のシェーダが出す（UsesExposureAndTonemap）。
            if (view.debug_view_mode == DebugViewMode::AmbientOcclusion &&
                screen_space_stack.IsActive<ScreenSpaceAmbientOcclusion>())
            {
                add_gtao_compute();
                add_gtao_upsample();
            }
            // デバッグ表示のフレームは SSR History Copy を足さないので、通常の表示に戻したフレームで古い色を使わない。
            if (keep_ssr_history && view.temporal_history != nullptr)
            {
                view.temporal_history->valid = false;
            }
            AddDebugViewPass(graph, output, view.debug_view_mode, d);
        }
        else
        {
            // compute のキューのパス（GTAO と SCGI のキャッシュの 4 パス）を先に足し、その結果を読むパス（GTAO
            // Upsample と SCGI の Resolve）とのあいだに、結果を読まない graphics のパスを置く。Render Graph
            // は登録の順に実行するので、続けて足すと、graphics のキューは compute の完了を待つだけになる。
            add_gtao_compute();
            const std::optional<SurfaceCacheGraphResources> scgi_resources =
                this->AddSurfaceCacheUpdate(graph, scene, view, models, materials, screen_space_stack);
            AddShadowMapPass(graph, d);
            if (!view.skip_exposure_and_post)
            {
                AddExposurePreparePass(graph, *this->active_post->exposure_state, this->heap, *this->active_post->root);
            }
            AddClusteredLightCullingPass(graph, d);
            AddEnvironmentPass(graph, d);
            add_gtao_upsample();
            // 接触影。Contact Shadows が無効ならパスを足さない（Deferred Lighting はマスクを 1 として扱う）。
            d.contact_shadows_mask = {};
            d.contact_shadows_opacity = 0.0f;
            if (screen_space_stack.IsActive<ContactShadows>())
            {
                const auto& contact = screen_space_stack.Get<ContactShadows>();
                d.contact_shadows_mask = AddContactShadowsPass(graph, d.contact_shadows_resources,
                                                               {.ring_index = d.ring_index,
                                                                .frame_offset = d.frame_offset,
                                                                .depth = d.targets.depth,
                                                                .width = d.width,
                                                                .height = d.height},
                                                               contact);
                d.contact_shadows_opacity = contact.opacity.value;
            }
            d.scgi_irradiance = scgi_resources
                                    ? this->AddSurfaceCacheResolve(graph, *scgi_resources, screen_space_stack)
                                    : RenderGraph::TextureHandle{};
            AddDeferredLightingPass(graph, d);
            // 空気遠近。シーンの Volume をカメラの位置で解き、Aerial Perspective のオーバーライドが
            // あって Enabled のときだけ、2 つのパスを足す。一様な環境（大気が無い）のときは足さない。
            const auto& eye = view.camera->position;
            // Render Pipeline Asset の Default Profile を、シーンの Volume の下に敷く（D-PH-63）。
            this->scene_volume_manager.SetDefaultProfile(
                this->default_profile_provider ? this->default_profile_provider() : nullptr);
            this->scene_volume_manager.Update(this->scene_volume_stack, scene.volumes, Vector3{eye.x, eye.y, eye.z},
                                              LayerMask{scene.camera ? scene.camera->volume_mask : 0xFFFFFFFFu});
            d.aerial_perspective_enabled =
                !scene.uniform_environment && ShouldAddAerialPerspectivePasses(this->scene_volume_stack);
            // 間接拡散だけの測定（lighting_debug 4）は、パストレーサの間接拡散だけの正解と同じ量にするため、
            // 空、トゥーン（直接光で描く）、空気遠近、SSR、半透明を Scene Color に足さない。
            // GI パネルの GiOnly（3）は、これらを足す前の動作のまま。
            const bool indirect_diffuse_only = d.lighting_debug == 4u;
            if (!indirect_diffuse_only)
            {
                AddSkyPass(graph, d);
            }
            if (!view.skip_render_features)
            {
                for (const RenderFeatureEntry& feature : AutoRegistry<RenderFeatureEntry>::GetEntries())
                {
                    if (!this->IsRenderFeatureDisabled(feature.name) &&
                        !(indirect_diffuse_only && feature.name == ToonRenderFeature::NAME))
                    {
                        feature.add_passes(graph, depth, d);
                    }
                }
            }
            // Render Feature（トゥーン）が Scene Color に描く不透明にも掛けるので、そのあと、Transparent の前に足す。
            // 深度 0 の画素（空）はシェーダが捨てるので、Sky のあとでも空は変わらない。
            if (d.aerial_perspective_enabled && !indirect_diffuse_only)
            {
                AddAerialPerspectiveLutPass(graph, d);
                AddAerialPerspectivePass(graph, d);
            }
            // 画面空間の反射。前のフレームの色（TAA の履歴）を拾うので、履歴が有効なときだけ足す（無ければ寄与は 0）。
            // 半透明は深度に書かないので、Transparent の前に合成する。
            if (!indirect_diffuse_only && screen_space_stack.IsActive<ScreenSpaceReflection>() &&
                pyramid.level_count > 1 && !view.IsUpscaling() && view.temporal_history != nullptr &&
                view.temporal_history->valid && d.atmosphere_luts != nullptr && d.reflection_probes != nullptr)
            {
                TemporalHistory& history = *view.temporal_history;
                d.ssr_inputs = {.ring_index = d.ring_index,
                                .frame_offset = d.frame_offset,
                                .depth = d.targets.depth,
                                .pyramid = pyramid,
                                .gbuffer0 = d.targets.gbuffer[0],
                                .gbuffer1 = d.targets.gbuffer[1],
                                .gbuffer2 = d.targets.gbuffer[2],
                                .ambient_occlusion = d.ambient_occlusion,
                                .scene_color = d.scene_color,
                                .history = history.color[history.write_index ^ 1u].get(),
                                .prefilter_index = d.atmosphere_luts->GetPrefilter().GetUavIndex(),
                                .dfg_index = d.atmosphere_luts->GetDfg().GetUavIndex(),
                                .probe_index = d.reflection_probes->GetProbeSrvIndex(),
                                .reflection_intensity = d.reflection_intensity,
                                .width = d.width,
                                .height = d.height,
                                .toon_receive = d.toon_receive_ssr};
                d.screen_space_reflection =
                    AddSsrPasses(graph, d.ssr_resources, d.ssr_inputs, screen_space_stack.Get<ScreenSpaceReflection>());
            }
            // TAA でないフレームは TAA が履歴を書かないので、次のフレームの SSR のために Scene Color を写す。
            if (keep_ssr_history && view.temporal_history != nullptr)
            {
                TemporalHistory& history = *view.temporal_history;
                if (!view.skip_exposure_and_post && pyramid.level_count > 1 &&
                    history.color[history.write_index] != nullptr)
                {
                    AddSsrHistoryCopyPass(graph, d.ssr_resources, d.scene_color, *history.color[history.write_index],
                                          d.ring_index, d.frame_offset);
                    history.write_index ^= 1u;
                    ++history.frame_index;
                    history.valid = true;
                    history.ssr_copy = true;
                }
                else
                {
                    history.valid = false;
                }
            }
            if (!d.transparent_draws.empty() && !indirect_diffuse_only)
            {
                AddTransparentPass(graph, depth, d);
            }
            if (!view.skip_exposure_and_post)
            {
                PrepareLensTextures(volume_stack != nullptr ? *volume_stack : *default_volume, materials,
                                    *this->active_post, this->render_counter);
                this->active_post->delta_seconds = scene.delta_seconds;
                // 背景の色は、露出とトーンマップ（Uber）のあとの Final が塗る。
                this->active_post->fill_background = d.fill_background;
                this->active_post->background_color[0] = d.background_color.x;
                this->active_post->background_color[1] = d.background_color.y;
                this->active_post->background_color[2] = d.background_color.z;
                this->active_post->background_depth = d.targets.depth;
                this->active_post->taa_inputs.motion_vectors = d.targets.motion_vectors;
                this->active_post->taa_inputs.depth = d.targets.depth;
                this->active_post->fxaa = SelectFinalPassFeatures(view).fxaa;
                AddPostProcessPasses(graph, volume_stack != nullptr ? *volume_stack : *default_volume,
                                     *this->active_post, view.IsUpscaling() ? view.output_width : d.width,
                                     view.IsUpscaling() ? view.output_height : d.height, d.camera_ev100, d.dither,
                                     d.scene_color, output);
                if (view.overlay_exposure_histogram)
                {
                    // パネルの EV100 は、デバッグを出すビュー（Scene View とヘッドレス）の露出を読み戻して出す。
                    AddExposureEvReadbackPass(graph, *this->active_post->exposure_state,
                                              GetPostTaaDebugSettings().exposure_ev100);
                }
                if (view.debug_view_mode == DebugViewMode::MotionVectors)
                {
                    AddMotionVectorDebugPass(graph, output, d, *this->active_post);
                }
                else if (view.debug_view_mode == DebugViewMode::TaaHistoryRejection)
                {
                    AddTaaHistoryRejectionDebugPass(graph, output, d, *this->active_post);
                }
                if (this->scgi_debug_view != nullptr && this->scgi_cache != nullptr && !this->scgi_unavailable)
                {
                    // GI パネルの Cell Index などは、露出とトーンマップを通さずに出力を上書きする（Off と GI Only
                    // は積まない）。
                    const SurfaceCacheDebugSettings& gi = GetSurfaceCacheDebugSettings();
                    this->scgi_debug_view->AddPass(graph, output, d, *this->active_post, *this->scgi_cache, gi.view);
                    this->scgi_debug_view->AddRayPass(graph, output, d, *this->active_post, *this->scgi_cache, gi);
                }
                if (ShouldOverlayExposureHistogram(GetPostTaaDebugSettings().show_exposure_histogram,
                                                   view.overlay_exposure_histogram))
                {
                    AddExposureHistogramDebugPass(graph, output, d, *this->active_post);
                }
            }
        }
        if (view.draw_mode == DrawMode::ShadedWireframe)
        {
            AddWireframePass(graph, output, false, d);
        }
    }

    namespace
    {
        // GatherSamples と Resolve は、同じフレームの入力を読む。
        SurfaceCacheResolveInputs MakeSurfaceCacheResolveInputs(const DeferredPassData& d)
        {
            return {.depth = d.targets.depth,
                    .normal = d.targets.gbuffer[2],
                    .motion = d.targets.motion_vectors,
                    .ring_index = d.ring_index,
                    .frame_offset = d.frame_offset,
                    .width = d.width,
                    .height = d.height};
        }
    }

    std::optional<SurfaceCacheGraphResources> DeferredRenderer::AddSurfaceCacheUpdate(
        RenderGraph::RenderGraph& graph, const RenderScene& scene, const RenderView& view,
        std::span<const GpuModel> models, MaterialCache& materials, const VolumeStack& stack)
    {
        // スタックの override_state は、どれかの Profile がこのパラメータを上書きしたときだけ true（AerialPerspective
        // と同じ）。
        const auto& state = stack.Get<SurfaceCacheGlobalIllumination>().state;
        if (this->scgi_unavailable || this->capture_device == nullptr || view.skip_render_features ||
            this->IsRenderFeatureDisabled(SurfaceCacheGIFeature::NAME) || !state.override_state ||
            state.value != SurfaceCacheState::Enabled || !Rhi::SupportsRayQuery(*this->capture_device))
        {
            return {};
        }
        DeferredPassData& d = this->data;
        // GatherSamples は半解像度の画素ごとに 1 つのサンプルを書く。
        const uint32_t sample_count = ((d.width + 1) / 2) * ((d.height + 1) / 2);
        const SurfaceCacheSettings settings = ResolveSurfaceCacheSettings(stack.Get<SurfaceCacheGlobalIllumination>());
        if (this->scgi_cache != nullptr && (this->scgi_cache->GetSampleCapacity() < sample_count ||
                                            this->scgi_cache->GetPatchCapacity() != settings.capacity))
        {
            // shortcut: 画面が大きくなったら GPU の完了を待ってキャッシュを作り直し、パッチを捨てる。
            // ウィンドウの大きさを変えるたびに止まるのが目立ったら、容量に余裕を持たせて作る。
            // パッチの表の容量（Quality）が変わったときも作り直す（FR-GI-05 の決めたこと 7）。
            if (!Report(this->frames.WaitIdle(), "SCGI を作り直す前に GPU を待てない"))
            {
                return {};
            }
            this->scgi_cache.reset();
        }
        if (this->scgi_raytracing == nullptr || this->scgi_cache == nullptr || this->scgi_resolver == nullptr)
        {
            // 1 つでも作れなければ、SCGI を止める（間接拡散は環境光に戻る）。
            this->scgi_unavailable = true;
            const auto directory = Report(Rhi::GetShaderDirectory(), "シェーダの場所を取得できない");
            if (!directory)
            {
                return {};
            }
            const std::filesystem::path shader_directory = *directory / "SurfaceCache";
            Rhi::Device& device = *this->capture_device;
            Rhi::ShaderCompiler compiler;
            constexpr uint32_t MAX_INSTANCES = 1024;
            constexpr uint32_t ROW_CAPACITY = 1024;
            constexpr uint32_t LIGHT_CAPACITY = 256;
            if (this->scgi_raytracing == nullptr)
            {
                auto created = Report(RaytracingScene::Create(device, this->heap, this->frame_count, MAX_INSTANCES),
                                      "SCGI のレイトレーシングのシーンを作れない");
                if (!created)
                {
                    return {};
                }
                this->scgi_raytracing = std::move(*created);
            }
            if (this->scgi_cache == nullptr)
            {
                auto created = Report(SurfaceCache::Create(device, this->heap, *d.root, compiler, shader_directory,
                                                           sample_count, ROW_CAPACITY, LIGHT_CAPACITY,
                                                           settings.capacity, this->surface_cache_trace_mode),
                                      "SCGI のキャッシュを作れない");
                if (!created)
                {
                    return {};
                }
                this->scgi_cache = std::move(*created);
            }
            if (this->scgi_resolver == nullptr)
            {
                auto created =
                    Report(SurfaceCacheResolver::Create(device, this->heap, *d.root, compiler, shader_directory),
                           "SCGI の Resolve を作れない");
                if (!created)
                {
                    return {};
                }
                this->scgi_resolver = std::move(*created);
            }
            if (this->scgi_statistics == nullptr)
            {
                auto created = Report(SurfaceCacheStatistics::Create(device, this->frame_count),
                                      "SCGI の統計の読み戻しを作れない");
                if (!created)
                {
                    return {};
                }
                this->scgi_statistics = std::move(*created);
            }
            if (this->scgi_debug_view == nullptr)
            {
                auto created = Report(
                    SurfaceCacheDebugViewPass::Create(device, *d.root, compiler, shader_directory, this->output_format),
                    "SCGI のデバッグ表示を作れない");
                if (!created)
                {
                    return {};
                }
                this->scgi_debug_view = std::move(*created);
            }
            this->scgi_unavailable = false;
        }

        this->scgi_frame = SurfaceCacheFrameInputs{.scene = &scene,
                                                   .raytracing = this->scgi_raytracing.get(),
                                                   .raytracing_slot = d.cluster_slot,
                                                   .models = models,
                                                   .materials = &materials,
                                                   .camera_position = view.camera ? view.camera->position : Float3{},
                                                   .size = settings.size,
                                                   .ray_count = settings.sample_count,
                                                   .temporal_smoothing = settings.temporal_smoothing,
                                                   .distance_fallback = settings.distance_fallback,
                                                   .warmup_multiplier = settings.warmup_multiplier,
                                                   .patch_budget = settings.patch_budget};
        this->scgi_sample_count = sample_count;
        // GI パネル（と Lighting ウィンドウ）の Reset Cache。Resolve の履歴の有無はグラフを組むときに
        // 読むので、パスを足す前に受け取り、このフレームの Allocate と Resolve から捨てた状態にする。
        ConsumeSurfaceCacheReset(*this->scgi_cache, this->scgi_resolver.get());
        // TLAS の構築（下の Update）の前に、スキニングした BLAS を今のポーズにする。
        const RenderGraph::BufferHandle acceleration_structures =
            this->scgi_raytracing->ImportAccelerationStructures(graph);
        const SurfaceCacheGraphResources resources = this->scgi_cache->ImportResources(graph, acceleration_structures);
        this->scgi_blas_update.AddPass(graph, *this->scgi_raytracing, scene, models, &materials, *this->skinning,
                                       acceleration_structures);
        graph.AddPass(
            "SurfaceCacheSceneUpdate",
            [acceleration_structures](RenderGraph::RenderGraphBuilder& builder) {
                builder.AllowPassCulling(false);
                // Prepare が書く表は Upload ヒープで、CPU が記録のときに書き終えるので宣言しない。
                builder.Write(acceleration_structures, RenderGraph::Access::AccelerationStructureWrite);
            },
            [this](RenderGraph::RenderGraphContext& context) {
                const SurfaceCacheFrameInputs& frame = this->scgi_frame;
                Rhi::CommandList& commands = context.GetCommandList();
                if (!Report(frame.raytracing->Update(commands, *frame.scene, frame.models, frame.materials,
                                                     frame.raytracing_slot),
                            "SCGI のレイトレーシングのシーンを更新できない"))
                {
                    return;
                }
                this->scgi_cache->UseGpuSamples(this->scgi_sample_count);
                this->scgi_cache->Prepare(frame);
            });
        this->scgi_resolver->AddGatherPass(graph, *this->scgi_cache, resources, MakeSurfaceCacheResolveInputs(d));
        this->scgi_cache->AddPasses(graph, resources);
        return resources;
    }

    RenderGraph::TextureHandle DeferredRenderer::AddSurfaceCacheResolve(RenderGraph::RenderGraph& graph,
                                                                        const SurfaceCacheGraphResources& resources,
                                                                        const VolumeStack& stack)
    {
        const SurfaceCacheSettings settings = ResolveSurfaceCacheSettings(stack.Get<SurfaceCacheGlobalIllumination>());
        graph.AddPass(
            "SurfaceCacheStatistics",
            [counters = resources.counters](RenderGraph::RenderGraphBuilder& builder) {
                builder.AllowPassCulling(false);
                builder.Read(counters, RenderGraph::Access::CopySource);
            },
            [this](RenderGraph::RenderGraphContext& context) {
                // 前に積んだ写しを読んでからパネルへ渡し、今のフレームのカウンタを次のスロットへ写す。
                if (Report(this->scgi_statistics->Update(), "SCGI の統計を読み戻せない"))
                {
                    PushSurfaceCacheDebugStatistics(this->scgi_statistics->GetUsedPatches(),
                                                    this->scgi_statistics->GetPatchCapacity());
                }
                this->scgi_statistics->RecordFromCopySource(context.GetCommandList(), *this->scgi_cache);
            });
        const auto irradiance =
            Report(this->scgi_resolver->AddPasses(graph, *this->scgi_cache, resources,
                                                  MakeSurfaceCacheResolveInputs(this->data),
                                                  SurfaceCacheResolveSettings{.intensity = settings.intensity}),
                   "SCGI の Resolve のパスを足せない");
        return irradiance ? *irradiance : RenderGraph::TextureHandle{};
    }

    Result<std::unique_ptr<ViewRenderState>> DeferredRenderer::CreateViewRenderState(Rhi::Format view_output_format)
    {
        const auto directory = Report(Rhi::GetShaderDirectory(), "シェーダの場所を取得できない");
        if (!directory)
        {
            return std::unexpected(directory.error());
        }
        Rhi::ShaderCompiler compiler;
        auto post = Report(PostProcessViewState::Create(*this->capture_device, this->heap, *this->data.root, compiler,
                                                        *directory, view_output_format),
                           "PostProcess の準備ができない");
        if (!post)
        {
            return std::unexpected(post.error());
        }
        (*post)->output_encoding = GetOutputEncoding(view_output_format);
        return std::make_unique<ViewRenderState>(std::move(*post));
    }

    LightingStats DeferredRenderer::CollectLightingStats()
    {
        if (this->render_counter == 0)
        {
            return {};
        }
        this->data.cluster_culler->CollectSlot((this->render_counter - 1) % this->frame_count);
        return this->data.cluster_culler->GetStats();
    }

    RenderHardwareInterface::Buffer& DeferredRenderer::GetReflectionProbeCube() noexcept
    {
        return this->data.reflection_probes->GetCube();
    }

    RenderHardwareInterface::Buffer& DeferredRenderer::GetAmbientSh9() noexcept
    {
        return this->data.atmosphere_luts->GetSh9();
    }

    RenderGraph::TextureHandle DeferredRenderer::GetSceneColor() const noexcept
    {
        return this->data.scene_color;
    }

    RenderGraph::TextureHandle DeferredRenderer::GetFinalInput() const noexcept
    {
        return this->active_post != nullptr ? this->active_post->final_input : RenderGraph::TextureHandle{};
    }

    const GBufferTargets& DeferredRenderer::GetGBufferTargets() const noexcept
    {
        return this->data.targets;
    }

    ExposureState* DeferredRenderer::GetExposureState() const noexcept
    {
        return this->post_state != nullptr ? this->post_state->exposure_state.get() : nullptr;
    }

    RenderGraph::TextureHandle DeferredRenderer::GetDebugView() const noexcept
    {
        return this->data.debug_view;
    }

    RenderGraph::TextureHandle DeferredRenderer::GetAmbientOcclusion() const noexcept
    {
        return this->data.ambient_occlusion;
    }

    RenderGraph::TextureHandle DeferredRenderer::GetScreenSpaceReflection() const noexcept
    {
        return this->data.screen_space_reflection;
    }

    void DeferredRenderer::SetToonScreenSpaceReceive(bool receive_ssao, bool receive_ssr) noexcept
    {
        this->data.toon_receive_ssao = receive_ssao;
        this->data.toon_receive_ssr = receive_ssr;
    }

    void DeferredRenderer::SetRendererFeatures(std::span<const Asset::RendererFeatureDesc> features)
    {
        this->disabled_render_features.clear();
        for (const Asset::RendererFeatureDesc& feature : features)
        {
            if (!feature.enabled)
            {
                this->disabled_render_features.push_back(feature.name);
            }
        }
    }

    bool DeferredRenderer::IsRenderFeatureDisabled(std::string_view name) const noexcept
    {
        return std::ranges::find(this->disabled_render_features, name) != this->disabled_render_features.end();
    }

    void DeferredRenderer::SetLightingMode(DeferredLightingMode mode) noexcept
    {
        this->lighting_mode = mode;
    }

    void DeferredRenderer::SetSurfaceCacheTraceMode(SurfaceCacheTraceMode mode) noexcept
    {
        this->surface_cache_trace_mode = mode;
    }

    void DeferredRenderer::SetDefaultVolumeProfileProvider(std::function<const VolumeProfile*()> provider)
    {
        this->default_profile_provider = std::move(provider);
    }
}
