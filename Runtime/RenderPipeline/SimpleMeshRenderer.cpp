#include "pch.h"

#include "RenderPipeline/SimpleMeshRenderer.h"

#include <array>
#include <cstring>

#include "Core/Assert.h"
#include "Core/Log.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"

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
        struct DrawConstants
        {
            Matrix4x4 world;
            Float4 base_color_factor;
            uint32_t vertex_buffer_index;
            uint32_t index_buffer_index;
            uint32_t texture_index;
            uint32_t frame_buffer_index;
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

        const uint32_t buffer_count = frames.GetFrameCount() * MAX_RENDERS_PER_FRAME;
        for (uint32_t i = 0; i < buffer_count; ++i)
        {
            auto buffer = Report(Rhi::Buffer::Create(device, {.size_bytes = 256, .heap = Rhi::BufferHeap::Upload}),
                                 "フレームの定数バッファを作れない");
            if (!buffer)
            {
                return std::unexpected(buffer.error());
            }
            if (const auto srv = (*buffer)->CreateSrv(heap); !srv)
            {
                return std::unexpected(srv.error());
            }
            renderer->frame_constants.push_back(std::move(*buffer));
        }
        return renderer;
    }

    void SimpleMeshRenderer::Render(const GpuModel& model, const Camera& camera, const SimpleLighting& lighting,
                                    Rhi::Texture& target, Rhi::Texture& depth)
    {
        Check(target.GetWidth() == depth.GetWidth() && target.GetHeight() == depth.GetHeight(),
              "描画先と深度の大きさが違う");

        // フレームが変わったら、次の組へ進む。BeginFrame が、使い回すフレームの GPU の完了を待っている。
        const uint64_t fence_value = this->frames.GetFrameFenceValue();
        if (fence_value != this->last_fence_value)
        {
            this->last_fence_value = fence_value;
            this->frame_slot = (this->frame_slot + 1) % this->frames.GetFrameCount();
            this->renders_in_frame = 0;
        }
        Check(this->renders_in_frame < MAX_RENDERS_PER_FRAME, "1 フレームに Render を呼べる回数を超えた");
        Rhi::Buffer& constants_buffer =
            *this->frame_constants[this->frame_slot * MAX_RENDERS_PER_FRAME + this->renders_in_frame];
        ++this->renders_in_frame;

        const float aspect = static_cast<float>(target.GetWidth()) / static_cast<float>(target.GetHeight());
        FrameConstants frame_data = {};
        frame_data.view_projection = camera.GetViewProjectionMatrix(aspect);
        frame_data.to_light = lighting.to_light;
        frame_data.sampler_index = Rhi::LINEAR_WRAP_SAMPLER_INDEX;
        frame_data.light_color = lighting.light_color;
        frame_data.ambient = lighting.ambient;
        std::memcpy(constants_buffer.Map().data(), &frame_data, sizeof(frame_data));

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
                const DrawConstants constants = {
                    .world = draw.world,
                    .base_color_factor = material.base_color_factor,
                    .vertex_buffer_index = primitive.vertices->GetSrvIndex(),
                    .index_buffer_index = primitive.indices->GetSrvIndex(),
                    .texture_index = model.textures[material.texture].GetSrvIndex(),
                    .frame_buffer_index = constants_buffer.GetSrvIndex(),
                };
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values;
                std::memcpy(values.data(), &constants, sizeof(constants));
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(primitive.index_count);
            }
        }
    }
}
