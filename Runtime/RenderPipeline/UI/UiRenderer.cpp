#include "pch.h"

#include "RenderPipeline/UI/UiRenderer.h"

#include <array>
#include <bit>
#include <cstring>
#include <format>

#include "Core/Assert.h"
#include "Core/Log.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderHardwareInterface/UploadRingBuffer.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/PostProcess/UberPass.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    UiRenderer::UiRenderer(Rhi::DescriptorHeap& heap_, Rhi::FrameResources& frames_, const Rhi::RootSignature& root_)
        : heap(heap_), frames(frames_), root(root_)
    {
    }

    UiRenderer::~UiRenderer() = default;

    Result<std::unique_ptr<UiRenderer>> UiRenderer::Create(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                           Rhi::FrameResources& frames, const Rhi::RootSignature& root,
                                                           Rhi::ShaderCompiler& compiler,
                                                           const std::filesystem::path& shader_directory)
    {
        std::unique_ptr<UiRenderer> renderer(new UiRenderer(heap, frames, root));
        const auto vertex = compiler.Compile(shader_directory / "UI.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
        const auto pixel = compiler.Compile(shader_directory / "UI.hlsl", "PSMain", Rhi::ShaderStage::Pixel);
        if (!vertex || !pixel)
        {
            LogError(vertex ? pixel.error().message : vertex.error().message);
            return std::unexpected(E_FAIL);
        }
        Rhi::GraphicsPipelineOptions options;
        // 裏返した四角（負の Scale、回転）も描く。
        options.double_sided = true;
        options.alpha_blend = true;
        auto pipeline = Rhi::GraphicsPipelineState::Create(device, root, *vertex, *pixel, UBER_OUTPUT_FORMAT, options);
        if (!pipeline)
        {
            LogError(std::format("UI 用の PSO を作れない: 0x{:08X}", static_cast<uint32_t>(pipeline.error())));
            return std::unexpected(pipeline.error());
        }
        renderer->pipeline = std::move(*pipeline);
        const auto ring_srv = frames.GetUploadRing().GetOrCreateSrv(heap);
        if (!ring_srv)
        {
            LogError(std::format("リングの SRV を作れない: 0x{:08X}", static_cast<uint32_t>(ring_srv.error())));
            return std::unexpected(ring_srv.error());
        }
        renderer->ring_srv_index = *ring_srv;
        return renderer;
    }

    void UiRenderer::AddPass(RenderGraph::RenderGraph& graph, const UiDrawList& list, MaterialCache& materials,
                             RenderGraph::TextureHandle target, uint32_t width, uint32_t height)
    {
        if (const uint64_t frame = this->frames.GetFrameFenceValue(); frame != this->batch_frame)
        {
            this->batch_frame = frame;
            this->batches.clear();
        }
        this->vertices.clear();
        const auto first_batch = static_cast<uint32_t>(this->batches.size());
        for (const UiImageItem& item : list.images)
        {
            // 読めない画像は白が返り、情報は空になる。Color だけで塗る。
            const uint32_t texture_index = materials.LoadTexture(item.texture, true);
            const auto info = materials.GetTextureInfo(item.texture, true);
            const Float2 texture_size =
                info ? Float2{static_cast<float>(info->width), static_cast<float>(info->height)} : Float2{};
            const size_t before = this->vertices.size();
            AppendUiImage(item, texture_size, this->vertices);
            if (this->vertices.size() > MAX_VERTEX_COUNT)
            {
                this->vertices.resize(before);
                if (!this->limit_warned)
                {
                    this->limit_warned = true;
                    LogWarning("UI", std::format("UI の頂点が上限の {} を超えた。超えた要素から先は描かない",
                                                 MAX_VERTEX_COUNT));
                }
                break;
            }
            const auto added = static_cast<uint32_t>(this->vertices.size() - before);
            if (added == 0)
            {
                continue;
            }
            // 順番は入れ替えない。続く要素の画像が同じときだけ、まとめる。
            if (this->batches.size() > first_batch && this->batches.back().texture_index == texture_index)
            {
                this->batches.back().vertex_count += added;
            }
            else
            {
                this->batches.push_back({.texture_index = texture_index,
                                         .first_vertex = static_cast<uint32_t>(before),
                                         .vertex_count = added});
            }
        }
        if (this->vertices.empty())
        {
            return;
        }
        const size_t bytes = this->vertices.size() * sizeof(UiVertex);
        const auto allocation = this->frames.GetUploadRing().Allocate(bytes);
        Check(allocation.has_value(), "UI の頂点をリングから取れない");
        Check(allocation->offset + bytes <= UINT32_MAX, "リングのオフセットが 32 ビットに入らない");
        std::memcpy(allocation->data.data(), this->vertices.data(), bytes);

        const auto ring_offset = static_cast<uint32_t>(allocation->offset);
        const auto batch_count = static_cast<uint32_t>(this->batches.size()) - first_batch;
        graph.AddPass(
            "UI", [target](RenderGraph::RenderGraphBuilder& builder) { builder.Write(target); },
            [this, target, first_batch, batch_count, ring_offset, width,
             height](RenderGraph::RenderGraphContext& context) {
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(this->heap);
                commands.SetPipeline(this->root, *this->pipeline, context.GetTexture(target));
                commands.SetViewportAndScissor(width, height);
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants{};
                constants[0] = this->ring_srv_index;
                constants[3] = Rhi::LINEAR_SAMPLER_INDEX;
                // px（左上が原点、Y は下向き）から、クリップ空間へ。
                constants[4] = std::bit_cast<uint32_t>(2.0f / static_cast<float>(width));
                constants[5] = std::bit_cast<uint32_t>(-2.0f / static_cast<float>(height));
                constants[6] = std::bit_cast<uint32_t>(-1.0f);
                constants[7] = std::bit_cast<uint32_t>(1.0f);
                for (uint32_t index = 0; index < batch_count; ++index)
                {
                    const Batch& batch = this->batches[first_batch + index];
                    constants[1] = ring_offset + batch.first_vertex * static_cast<uint32_t>(sizeof(UiVertex));
                    constants[2] = batch.texture_index;
                    commands.SetRootConstants(std::span<const uint32_t>(constants));
                    commands.Draw(batch.vertex_count);
                }
            });
    }
}
