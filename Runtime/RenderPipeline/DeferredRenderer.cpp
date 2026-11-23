#include "pch.h"

#include "RenderPipeline/DeferredRenderer.h"

#include <array>
#include <cstring>

#include "Core/Assert.h"
#include "Core/Log.h"
#include "Core/PhysicalCamera.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderHardwareInterface/UploadRingBuffer.h"
#include "RenderPipeline/Exposure.h"
#include "RenderPipeline/FrameConstants.h"
#include "RenderPipeline/LitMaterial.h"
#include "RenderPipeline/Passes/DeferredLightingPass.h"
#include "RenderPipeline/Passes/DepthPrepass.h"
#include "RenderPipeline/Passes/GBufferPass.h"
#include "RenderPipeline/Passes/DebugViewPass.h"
#include "RenderPipeline/Passes/TonemapPass.h"
#include "RenderPipeline/Passes/WireframePass.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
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
    }

    DeferredRenderer::DeferredRenderer(Rhi::DescriptorHeap& heap_, Rhi::FrameResources& frames_)
        : heap(heap_), frames(frames_)
    {
        this->data.heap = &heap_;
    }

    DeferredRenderer::~DeferredRenderer() = default;

    Result<std::unique_ptr<DeferredRenderer>> DeferredRenderer::Create(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                                       Rhi::FrameResources& frames,
                                                                       Rhi::Format output_format)
    {
        Check(output_format == Rhi::Format::Rgba8Unorm || output_format == Rhi::Format::Rgba8UnormSrgb,
              "仮の出力のパスは Rgba8Unorm か Rgba8UnormSrgb だけ");
        std::unique_ptr<DeferredRenderer> renderer(new DeferredRenderer(heap, frames));
        DeferredPassData& data = renderer->data;
        data.encode_srgb = output_format == Rhi::Format::Rgba8Unorm;

        const auto directory = Report(Rhi::GetShaderDirectory(), "シェーダの場所を取得できない");
        if (!directory)
        {
            return std::unexpected(directory.error());
        }
        Rhi::ShaderCompiler compiler;
        const auto prepass = CompilePair(compiler, *directory, "DepthPrepass.hlsl");
        const auto gbuffer = CompilePair(compiler, *directory, "GBuffer.hlsl");
        const auto lighting = CompilePair(compiler, *directory, "DeferredLighting.hlsl");
        const auto tonemap = CompilePair(compiler, *directory, "Tonemap.hlsl");
        const auto debug_view = CompilePair(compiler, *directory, "DebugView.hlsl");
        const auto debug_present = CompilePair(compiler, *directory, "DebugView.hlsl", "VSMain", "PSPresent");
        const auto background_fill = CompilePair(compiler, *directory, "DebugView.hlsl", "VSMain", "PSFill");
        const auto wireframe = CompilePair(compiler, *directory, "Wireframe.hlsl");
        if (!prepass || !gbuffer || !lighting || !tonemap || !debug_view || !debug_present || !background_fill ||
            !wireframe)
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
        data.lighting = std::move(*lighting_pso);
        auto tonemap_pso = Report(Rhi::GraphicsPipelineState::Create(device, *data.root, tonemap->vertex,
                                                                     tonemap->pixel, output_format, fullscreen_options),
                                  "Tonemap の PSO を作れない");
        if (!tonemap_pso)
        {
            return std::unexpected(tonemap_pso.error());
        }
        data.tonemap = std::move(*tonemap_pso);

        // デバッグ表示と Wireframe（FR-SV-08）。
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

    void DeferredRenderer::PrepareDraws(const RenderScene& scene, const RenderView& view,
                                        std::span<const GpuModel> models, MaterialCache& materials)
    {
        DeferredPassData& d = this->data;
        d.draws.clear();
        if (!view.camera)
        {
            return;
        }

        uint32_t primitive_total = 0;
        for (const RenderMeshItem& item : scene.meshes)
        {
            if (item.model < models.size() && item.mesh < models[item.model].meshes.size())
            {
                primitive_total += static_cast<uint32_t>(models[item.model].meshes[item.mesh].primitives.size());
            }
        }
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
        frame.camera_position = view.camera->position;
        frame.sampler_index = Rhi::LINEAR_WRAP_SAMPLER_INDEX;
        frame.screen = {static_cast<float>(view.width), static_cast<float>(view.height),
                        1.0f / static_cast<float>(view.width), 1.0f / static_cast<float>(view.height)};
        // 最初の Directional の光だけを使う。光が無いときは、光なし。
        for (const RenderLight& light : scene.lights)
        {
            if (light.type == RenderLightType::Directional)
            {
                frame.to_light = light.to_light;
                frame.light_radiance = {light.color.x * light.intensity, light.color.y * light.intensity,
                                        light.color.z * light.intensity};
                break;
            }
        }
        std::memcpy(base, &frame, sizeof(frame));
        d.frame_offset = base_offset;

        const uint32_t white = materials.GetWhiteTextureIndex();
        uint32_t object_count = 0;
        for (const RenderMeshItem& item : scene.meshes)
        {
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
                if (material == nullptr || material->transparent)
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
                object.flags = material->has_metallic_gloss_map ? OBJECT_FLAG_METALLIC_GLOSS_MAP : 0;
                Check(object_count < primitive_total, "物体の定数の数が、数えた数を超えた");
                const uint64_t object_offset =
                    sizeof(FrameConstants) + uint64_t{object_count} * sizeof(ObjectConstants);
                std::memcpy(base + object_offset, &object, sizeof(object));
                ++object_count;

                d.draws.push_back({.vertex_index = primitive.vertices->GetSrvIndex(),
                                   .index_index = primitive.indices->GetSrvIndex(),
                                   .index_count = primitive.index_count,
                                   .object_offset = base_offset + static_cast<uint32_t>(object_offset),
                                   .double_sided = material->double_sided});
            }
        }
    }

    void DeferredRenderer::Render(RenderGraph::RenderGraph& graph, const RenderScene& scene, const RenderView& view,
                                  std::span<const GpuModel> models, MaterialCache& materials,
                                  RenderGraph::TextureHandle output)
    {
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
        d.width = view.width;
        d.height = view.height;
        // カメラが無い（Scene View など）ときは、既定の物理カメラの値で露出を決める。
        d.exposure = scene.camera
                         ? ComputeExposureFromEv100(
                               ComputeEv100(scene.camera->aperture, scene.camera->shutter_speed, scene.camera->iso))
                         : ComputeExposureFromEv100(
                               ComputeEv100(DEFAULT_CAMERA_APERTURE, DEFAULT_CAMERA_SHUTTER_SPEED, DEFAULT_CAMERA_ISO));
        this->PrepareDraws(scene, view, models, materials);

        const RenderGraph::TextureHandle depth =
            graph.ImportTexture("Depth", {.width = view.width,
                                          .height = view.height,
                                          .format = DEPTH_FORMAT,
                                          .initial_state = Rhi::ResourceState::DepthWrite,
                                          .final_state = Rhi::ResourceState::DepthWrite});
        graph.SetImportedTexture(depth, *view.depth);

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
        if (view.debug_view_mode != DebugViewMode::None)
        {
            // Deferred Lighting から Tonemap までの代わり。露出もトーンマップも通さない。
            AddDebugViewPass(graph, output, view.debug_view_mode, d);
        }
        else
        {
            AddDeferredLightingPass(graph, d);
            AddTonemapPass(graph, output, d);
        }
        if (view.draw_mode == DrawMode::ShadedWireframe)
        {
            AddWireframePass(graph, output, false, d);
        }
    }

    RenderGraph::TextureHandle DeferredRenderer::GetSceneColor() const noexcept
    {
        return this->data.scene_color;
    }

    const GBufferTargets& DeferredRenderer::GetGBufferTargets() const noexcept
    {
        return this->data.targets;
    }

    RenderGraph::TextureHandle DeferredRenderer::GetDebugView() const noexcept
    {
        return this->data.debug_view;
    }
}
