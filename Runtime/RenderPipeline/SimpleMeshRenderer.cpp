#include "pch.h"

#include "RenderPipeline/SimpleMeshRenderer.h"

#include <algorithm>
#include <array>
#include <cstring>

#include "Core/Assert.h"
#include "Core/Log.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderHardwareInterface/UploadRingBuffer.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;

        struct ResolvedMaterial
        {
            const GpuModel* model = nullptr;
            const GpuMaterial* material = nullptr;
        };

        // マテリアルは、描画項目の指定があればそれ、無ければプリミティブが持つもの（通常の描画と ID バッファの描画で
        // 同じ解決にする）。
        ResolvedMaterial ResolveMaterial(const RenderScene& scene, std::span<const GpuModel> models,
                                         const GpuModel& model, const RenderMeshItem& item,
                                         const GpuPrimitive& primitive, uint32_t primitive_index)
        {
            ResolvedMaterial resolved{.model = &model, .material = &model.materials[primitive.material]};
            if (primitive_index < item.material_count)
            {
                const RenderMaterialRef& reference = scene.materials[item.material_first + primitive_index];
                // 指したモデルをまだ載せていないときは、プリミティブが持つマテリアルのまま。
                if (reference.model != NO_MODEL)
                {
                    Check(reference.model < models.size(), "描画項目のマテリアルのモデルの番号が表の外");
                    if (reference.material < models[reference.model].materials.size())
                    {
                        resolved.model = &models[reference.model];
                        resolved.material = &resolved.model->materials[reference.material];
                    }
                }
            }
            return resolved;
        }

        // SimpleLit.hlsl の「フレームの定数バッファ」の並び（float 28 個）。
        struct FrameConstants
        {
            Matrix4x4 view_projection;
            Float3 to_light;
            uint32_t sampler_index;
            Float3 light_color;
            float padding0;
            Float3 ambient;
            float padding1;
        };
        static_assert(sizeof(FrameConstants) == 112);
        static_assert(offsetof(FrameConstants, to_light) == 64);
        static_assert(offsetof(FrameConstants, light_color) == 80);
        static_assert(offsetof(FrameConstants, ambient) == 96);

        // 1 回の描画のルート定数。24 個の 32 ビット値で、SimpleLit.hlsl の cbuffer と同じ並び。
        // ワールド行列は、アフィン変換の最後の列（0, 0, 0, 1）を省き、列ごとの 3 本の float4 で渡す
        // （リングのオフセットの分を空けるため）。
        struct DrawConstants
        {
            Float4 world_column0;
            Float4 world_column1;
            Float4 world_column2;
            Float4 base_color_factor;
            uint32_t vertex_buffer_index;
            uint32_t index_buffer_index;
            uint32_t texture_index;
            uint32_t frame_ring_index;
            uint32_t frame_ring_offset;
            uint32_t entity_id;
            uint32_t padding[2];
        };
        static_assert(sizeof(DrawConstants) == Rhi::RootSignature::CONSTANT_COUNT * 4);

        template <typename T> Result<T> Report(Result<T> result, std::string_view what)
        {
            if (!result)
            {
                LogError(std::format("{}: 0x{:08X}", what, static_cast<uint32_t>(result.error())));
            }
            return result;
        }
    }

    SimpleMeshRenderer::SimpleMeshRenderer(Rhi::DescriptorHeap& heap_, Rhi::FrameResources& frames_)
        : heap(heap_), frames(frames_)
    {
    }

    SimpleMeshRenderer::~SimpleMeshRenderer() = default;

    Result<std::unique_ptr<SimpleMeshRenderer>> SimpleMeshRenderer::Create(Rhi::Device& device,
                                                                           Rhi::DescriptorHeap& heap,
                                                                           Rhi::FrameResources& frames,
                                                                           Rhi::Format color_format)
    {
        std::unique_ptr<SimpleMeshRenderer> renderer(new SimpleMeshRenderer(heap, frames));

        const auto directory = Report(Rhi::GetShaderDirectory(), "シェーダの場所を取得できない");
        if (!directory)
        {
            return std::unexpected(directory.error());
        }
        Rhi::ShaderCompiler compiler;
        const auto vertex = compiler.Compile(*directory / "SimpleLit.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
        const auto pixel = compiler.Compile(*directory / "SimpleLit.hlsl", "PSMain", Rhi::ShaderStage::Pixel);
        if (!vertex || !pixel)
        {
            LogError(vertex ? pixel.error().message : vertex.error().message);
            return std::unexpected(E_FAIL);
        }
        auto root = Report(Rhi::RootSignature::Create(device), "ルートシグネチャを作れない");
        if (!root)
        {
            return std::unexpected(root.error());
        }
        renderer->root = std::move(*root);

        Rhi::GraphicsPipelineOptions options;
        options.depth_format = Rhi::Format::D32FloatS8X24Uint;
        auto pipeline =
            Report(Rhi::GraphicsPipelineState::Create(device, *renderer->root, *vertex, *pixel, color_format, options),
                   "描画用の PSO を作れない");
        if (!pipeline)
        {
            return std::unexpected(pipeline.error());
        }
        renderer->pipeline = std::move(*pipeline);
        options.double_sided = true;
        auto double_sided =
            Report(Rhi::GraphicsPipelineState::Create(device, *renderer->root, *vertex, *pixel, color_format, options),
                   "両面描画の PSO を作れない");
        if (!double_sided)
        {
            return std::unexpected(double_sided.error());
        }
        renderer->double_sided_pipeline = std::move(*double_sided);

        // 選択アウトラインのマスク用。頂点は同じで、ピクセルシェーダだけ MaskPSMain。深度は使わない。
        const auto mask_pixel = compiler.Compile(*directory / "SimpleLit.hlsl", "MaskPSMain", Rhi::ShaderStage::Pixel);
        if (!mask_pixel)
        {
            LogError(mask_pixel.error().message);
            return std::unexpected(E_FAIL);
        }
        Rhi::GraphicsPipelineOptions mask_options;
        mask_options.double_sided = true;
        auto mask = Report(Rhi::GraphicsPipelineState::Create(device, *renderer->root, *vertex, *mask_pixel,
                                                              Rhi::Format::Rgba8Unorm, mask_options),
                           "選択マスク用の PSO を作れない");
        if (!mask)
        {
            return std::unexpected(mask.error());
        }
        renderer->mask_pipeline = std::move(*mask);

        // ID バッファ用（FR-SV-04）。頂点は同じで、ピクセルシェーダだけ IdPSMain。R32_UINT と深度に描く。
        const auto id_pixel = compiler.Compile(*directory / "SimpleLit.hlsl", "IdPSMain", Rhi::ShaderStage::Pixel);
        if (!id_pixel)
        {
            LogError(id_pixel.error().message);
            return std::unexpected(E_FAIL);
        }
        // 通常の描画と同じに、片面のマテリアルは裏面を描かない（画面に写らない面を選べないように）。
        Rhi::GraphicsPipelineOptions id_options;
        id_options.depth_format = Rhi::Format::D32FloatS8X24Uint;
        auto id = Report(Rhi::GraphicsPipelineState::Create(device, *renderer->root, *vertex, *id_pixel,
                                                            Rhi::Format::R32Uint, id_options),
                         "ID バッファ用の PSO を作れない");
        if (!id)
        {
            return std::unexpected(id.error());
        }
        renderer->id_pipeline = std::move(*id);
        id_options.double_sided = true;
        auto id_double_sided = Report(Rhi::GraphicsPipelineState::Create(device, *renderer->root, *vertex, *id_pixel,
                                                                         Rhi::Format::R32Uint, id_options),
                                      "ID バッファ用の両面 PSO を作れない");
        if (!id_double_sided)
        {
            return std::unexpected(id_double_sided.error());
        }
        renderer->id_double_sided_pipeline = std::move(*id_double_sided);

        // フレームごとの定数は、FrameResources のリングから取る。リング全体を読む SRV は 1 回だけ作る。
        const auto ring_srv = Report(frames.GetUploadRing().GetOrCreateSrv(heap), "リングの SRV を作れない");
        if (!ring_srv)
        {
            return std::unexpected(ring_srv.error());
        }
        renderer->ring_srv_index = *ring_srv;
        return renderer;
    }

    void SimpleMeshRenderer::Render(const GpuModel& model, const Camera& camera, const SimpleLighting& lighting,
                                    Rhi::Texture& target, Rhi::Texture& depth)
    {
        RenderScene& scene = this->single_model_scene;
        scene.Clear();
        for (const GpuDraw& draw : model.draws)
        {
            scene.meshes.push_back({.world = draw.world, .model = 0, .mesh = draw.mesh});
        }
        scene.camera = RenderCamera{.camera = camera};
        scene.lights.push_back({.type = RenderLightType::Directional,
                                .to_light = lighting.to_light,
                                .color = lighting.light_color,
                                .intensity = 1.0f});
        scene.ambient = lighting.ambient;
        this->Render(scene, std::span<const GpuModel>(&model, 1), target, depth);
    }

    bool SimpleMeshRenderer::RenderSelectionMask(const RenderScene& scene, std::span<const GpuModel> models,
                                                 Rhi::Texture& mask)
    {
        if (!scene.camera ||
            std::ranges::none_of(scene.meshes, [](const RenderMeshItem& item) { return item.selected; }))
        {
            return false;
        }
        Rhi::CommandList& commands = this->frames.GetCommandList();
        commands.ClearRenderTarget(mask, {0.0f, 0.0f, 0.0f, 0.0f});

        const float aspect = static_cast<float>(mask.GetWidth()) / static_cast<float>(mask.GetHeight());
        FrameConstants frame_data = {};
        frame_data.view_projection = scene.camera->camera.GetViewProjectionMatrix(aspect);
        frame_data.sampler_index = Rhi::LINEAR_WRAP_SAMPLER_INDEX;
        const auto allocation = this->frames.GetUploadRing().Allocate(sizeof(FrameConstants));
        Check(allocation.has_value(), "フレームの定数をリングから取れない");
        std::memcpy(allocation->data.data(), &frame_data, sizeof(frame_data));
        Check(allocation->offset <= UINT32_MAX, "リングのオフセットが 32 ビットに入らない");
        const uint32_t frame_ring_offset = static_cast<uint32_t>(allocation->offset);

        commands.SetDescriptorHeaps(this->heap);
        commands.SetPipeline(*this->root, *this->mask_pipeline, mask);
        commands.SetViewportAndScissor(mask.GetWidth(), mask.GetHeight());
        for (const RenderMeshItem& item : scene.meshes)
        {
            if (!item.selected || item.model >= models.size())
            {
                continue;
            }
            const GpuModel& model = models[item.model];
            if (item.mesh >= model.meshes.size())
            {
                continue;
            }
            const auto& m = item.world.m;
            for (const GpuPrimitive& primitive : model.meshes[item.mesh].primitives)
            {
                const DrawConstants constants = {
                    .world_column0 = {m[0][0], m[1][0], m[2][0], m[3][0]},
                    .world_column1 = {m[0][1], m[1][1], m[2][1], m[3][1]},
                    .world_column2 = {m[0][2], m[1][2], m[2][2], m[3][2]},
                    .base_color_factor = {1, 1, 1, 1},
                    .vertex_buffer_index = primitive.vertices->GetSrvIndex(),
                    .index_buffer_index = primitive.indices->GetSrvIndex(),
                    .texture_index = 0,
                    .frame_ring_index = this->ring_srv_index,
                    .frame_ring_offset = frame_ring_offset,
                    .entity_id = 0,
                    .padding = {},
                };
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values;
                std::memcpy(values.data(), &constants, sizeof(constants));
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(primitive.index_count);
            }
        }
        return true;
    }

    bool SimpleMeshRenderer::RenderIds(const RenderScene& scene, std::span<const GpuModel> models,
                                       Rhi::Texture& id_target, Rhi::Texture& id_depth)
    {
        Check(id_target.GetWidth() == id_depth.GetWidth() && id_target.GetHeight() == id_depth.GetHeight(),
              "ID バッファと深度の大きさが違う");
        if (!scene.camera)
        {
            return false;
        }
        Rhi::CommandList& commands = this->frames.GetCommandList();
        const float aspect = static_cast<float>(id_target.GetWidth()) / static_cast<float>(id_target.GetHeight());
        FrameConstants frame_data = {};
        frame_data.view_projection = scene.camera->camera.GetViewProjectionMatrix(aspect);
        frame_data.sampler_index = Rhi::LINEAR_WRAP_SAMPLER_INDEX;
        const auto allocation = this->frames.GetUploadRing().Allocate(sizeof(FrameConstants));
        Check(allocation.has_value(), "フレームの定数をリングから取れない");
        std::memcpy(allocation->data.data(), &frame_data, sizeof(frame_data));
        Check(allocation->offset <= UINT32_MAX, "リングのオフセットが 32 ビットに入らない");
        const uint32_t frame_ring_offset = static_cast<uint32_t>(allocation->offset);

        commands.SetDescriptorHeaps(this->heap);
        commands.SetViewportAndScissor(id_target.GetWidth(), id_target.GetHeight());
        const Rhi::GraphicsPipelineState* current = nullptr;
        for (const RenderMeshItem& item : scene.meshes)
        {
            if (item.entity_index == 0 || item.model >= models.size())
            {
                continue;
            }
            const GpuModel& model = models[item.model];
            if (item.mesh >= model.meshes.size())
            {
                continue;
            }
            const auto& m = item.world.m;
            uint32_t primitive_index = 0;
            for (const GpuPrimitive& primitive : model.meshes[item.mesh].primitives)
            {
                // 通常の描画と同じマテリアルで、裏面の扱い（片面か両面か）とアルファの抜きをそろえる。
                const ResolvedMaterial resolved =
                    ResolveMaterial(scene, models, model, item, primitive, primitive_index);
                ++primitive_index;
                const GpuMaterial& material = *resolved.material;
                const Rhi::GraphicsPipelineState* wanted =
                    material.double_sided ? this->id_double_sided_pipeline.get() : this->id_pipeline.get();
                if (wanted != current)
                {
                    commands.SetPipeline(*this->root, *wanted, id_target, id_depth);
                    current = wanted;
                }
                const DrawConstants constants = {
                    .world_column0 = {m[0][0], m[1][0], m[2][0], m[3][0]},
                    .world_column1 = {m[0][1], m[1][1], m[2][1], m[3][1]},
                    .world_column2 = {m[0][2], m[1][2], m[2][2], m[3][2]},
                    .base_color_factor = material.base_color_factor,
                    .vertex_buffer_index = primitive.vertices->GetSrvIndex(),
                    .index_buffer_index = primitive.indices->GetSrvIndex(),
                    .texture_index = resolved.model->textures[material.texture].GetSrvIndex(),
                    .frame_ring_index = this->ring_srv_index,
                    .frame_ring_offset = frame_ring_offset,
                    .entity_id = item.entity_index,
                    .padding = {},
                };
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values;
                std::memcpy(values.data(), &constants, sizeof(constants));
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(primitive.index_count);
            }
        }
        return true;
    }

    void SimpleMeshRenderer::Render(const RenderScene& scene, std::span<const GpuModel> models, Rhi::Texture& target,
                                    Rhi::Texture& depth)
    {
        Check(target.GetWidth() == depth.GetWidth() && target.GetHeight() == depth.GetHeight(),
              "描画先と深度の大きさが違う");

        Rhi::CommandList& commands = this->frames.GetCommandList();
        commands.ClearDepthStencil(depth);
        if (!scene.camera)
        {
            return;
        }

        // 最初の Directional の光だけを使う（Deferred 描画の骨格 FR-RND-01 までの仮のもの）。光が無いときは、光なし。
        Float3 to_light = {0, 1, 0};
        Float3 light_color = {0, 0, 0};
        for (const RenderLight& light : scene.lights)
        {
            if (light.type == RenderLightType::Directional)
            {
                to_light = light.to_light;
                light_color = {light.color.x * light.intensity, light.color.y * light.intensity,
                               light.color.z * light.intensity};
                break;
            }
        }

        const float aspect = static_cast<float>(target.GetWidth()) / static_cast<float>(target.GetHeight());
        FrameConstants frame_data = {};
        frame_data.view_projection = scene.camera->camera.GetViewProjectionMatrix(aspect);
        frame_data.to_light = to_light;
        frame_data.sampler_index = Rhi::LINEAR_WRAP_SAMPLER_INDEX;
        frame_data.light_color = light_color;
        frame_data.ambient = scene.ambient;
        // リングの範囲は、GPU がこのフレームを終えるまで再利用されない。足りなければ、リングが古いフレームを待つ。
        const auto allocation = this->frames.GetUploadRing().Allocate(sizeof(FrameConstants));
        Check(allocation.has_value(), "フレームの定数をリングから取れない");
        std::memcpy(allocation->data.data(), &frame_data, sizeof(frame_data));
        Check(allocation->offset <= UINT32_MAX, "リングのオフセットが 32 ビットに入らない");
        const uint32_t frame_ring_offset = static_cast<uint32_t>(allocation->offset);

        commands.SetDescriptorHeaps(this->heap);
        commands.SetViewportAndScissor(target.GetWidth(), target.GetHeight());

        const Rhi::GraphicsPipelineState* current = nullptr;
        for (const RenderMeshItem& item : scene.meshes)
        {
            Check(item.model < models.size(), "描画項目のモデルの番号が表の外");
            const GpuModel& model = models[item.model];
            // まだ GPU に載せていないモデル（meshes が空）の項目は描かない。
            if (item.mesh >= model.meshes.size())
            {
                continue;
            }
            uint32_t primitive_index = 0;
            for (const GpuPrimitive& primitive : model.meshes[item.mesh].primitives)
            {
                const ResolvedMaterial resolved =
                    ResolveMaterial(scene, models, model, item, primitive, primitive_index);
                const GpuModel* material_model = resolved.model;
                ++primitive_index;
                const GpuMaterial& material = *resolved.material;
                const Rhi::GraphicsPipelineState* wanted =
                    material.double_sided ? this->double_sided_pipeline.get() : this->pipeline.get();
                if (wanted != current)
                {
                    commands.SetPipeline(*this->root, *wanted, target, depth);
                    current = wanted;
                }
                const auto& m = item.world.m;
                const DrawConstants constants = {
                    .world_column0 = {m[0][0], m[1][0], m[2][0], m[3][0]},
                    .world_column1 = {m[0][1], m[1][1], m[2][1], m[3][1]},
                    .world_column2 = {m[0][2], m[1][2], m[2][2], m[3][2]},
                    .base_color_factor = material.base_color_factor,
                    .vertex_buffer_index = primitive.vertices->GetSrvIndex(),
                    .index_buffer_index = primitive.indices->GetSrvIndex(),
                    .texture_index = material_model->textures[material.texture].GetSrvIndex(),
                    .frame_ring_index = this->ring_srv_index,
                    .frame_ring_offset = frame_ring_offset,
                    .entity_id = 0,
                    .padding = {},
                };
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values;
                std::memcpy(values.data(), &constants, sizeof(constants));
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(primitive.index_count);
            }
        }
    }
}
