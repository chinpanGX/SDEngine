#include "pch.h"

#include "RenderPipeline/SimpleMeshRenderer.h"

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
            uint32_t padding[3];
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
        Check(target.GetWidth() == depth.GetWidth() && target.GetHeight() == depth.GetHeight(),
              "描画先と深度の大きさが違う");

        const float aspect = static_cast<float>(target.GetWidth()) / static_cast<float>(target.GetHeight());
        FrameConstants frame_data = {};
        frame_data.view_projection = camera.GetViewProjectionMatrix(aspect);
        frame_data.to_light = lighting.to_light;
        frame_data.sampler_index = Rhi::LINEAR_WRAP_SAMPLER_INDEX;
        frame_data.light_color = lighting.light_color;
        frame_data.ambient = lighting.ambient;
        // リングの範囲は、GPU がこのフレームを終えるまで再利用されない。足りなければ、リングが古いフレームを待つ。
        const auto allocation = this->frames.GetUploadRing().Allocate(sizeof(FrameConstants));
        Check(allocation.has_value(), "フレームの定数をリングから取れない");
        std::memcpy(allocation->data.data(), &frame_data, sizeof(frame_data));
        Check(allocation->offset <= UINT32_MAX, "リングのオフセットが 32 ビットに入らない");
        const uint32_t frame_ring_offset = static_cast<uint32_t>(allocation->offset);

        Rhi::CommandList& commands = this->frames.GetCommandList();
        commands.ClearDepthStencil(depth);
        commands.SetDescriptorHeaps(this->heap);
        commands.SetViewportAndScissor(target.GetWidth(), target.GetHeight());

        const Rhi::GraphicsPipelineState* current = nullptr;
        for (const GpuDraw& draw : model.draws)
        {
            for (const GpuPrimitive& primitive : model.meshes[draw.mesh].primitives)
            {
                const GpuMaterial& material = model.materials[primitive.material];
                const Rhi::GraphicsPipelineState* wanted =
                    material.double_sided ? this->double_sided_pipeline.get() : this->pipeline.get();
                if (wanted != current)
                {
                    commands.SetPipeline(*this->root, *wanted, target, depth);
                    current = wanted;
                }
                const auto& m = draw.world.m;
                const DrawConstants constants = {
                    .world_column0 = {m[0][0], m[1][0], m[2][0], m[3][0]},
                    .world_column1 = {m[0][1], m[1][1], m[2][1], m[3][1]},
                    .world_column2 = {m[0][2], m[1][2], m[2][2], m[3][2]},
                    .base_color_factor = material.base_color_factor,
                    .vertex_buffer_index = primitive.vertices->GetSrvIndex(),
                    .index_buffer_index = primitive.indices->GetSrvIndex(),
                    .texture_index = model.textures[material.texture].GetSrvIndex(),
                    .frame_ring_index = this->ring_srv_index,
                    .frame_ring_offset = frame_ring_offset,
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
