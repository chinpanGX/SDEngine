#include "pch.h"

#include "RenderPipeline/Passes/SurfaceCacheDebugViewPass.h"

#include <algorithm>
#include <bit>
#include <span>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderPipeline/Passes/DeferredPassData.h"
#include "RenderPipeline/Passes/SurfaceCachePass.h"
#include "RenderPipeline/Passes/SurfaceCacheResolvePass.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"
#include "RenderPipeline/SurfaceCache/SurfaceCache.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheDebugPanel.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        // DebugView.hlsl の DEBUG_CELL_INDEX など。Off と GiOnly はここに来ない。
        uint32_t ToShaderMode(SurfaceCacheDebugView view) noexcept
        {
            switch (view)
            {
            case SurfaceCacheDebugView::CellIndex:
                return 1;
            case SurfaceCacheDebugView::SampleCount:
                return 2;
            case SurfaceCacheDebugView::PatchAge:
                return 3;
            default:
                return 0;
            }
        }

        Result<std::unique_ptr<Rhi::GraphicsPipelineState>> CreatePipeline(
            Rhi::Device& device, const Rhi::RootSignature& root, Rhi::ShaderCompiler& compiler,
            const std::filesystem::path& path, Rhi::Format output_format, const Rhi::GraphicsPipelineOptions& options)
        {
            const auto vertex = compiler.Compile(path, "VSMain", Rhi::ShaderStage::Vertex);
            const auto pixel = compiler.Compile(path, "PSMain", Rhi::ShaderStage::Pixel);
            if (!vertex || !pixel)
            {
                return std::unexpected(E_FAIL);
            }
            return Rhi::GraphicsPipelineState::Create(device, root, *vertex, *pixel, output_format, options);
        }

        // 下位 16 bit と上位 16 bit に 2 つの値を詰める（RayVisualization.hlsl の UnpackPair）。
        uint32_t PackPair(uint32_t x, uint32_t y) noexcept
        {
            return (x & 0xffffu) | ((y & 0xffffu) << 16);
        }

        // RayVisualization.hlsl の VERTICES_PER_LINE x MAX_RAY_LINES。
        constexpr uint32_t RAY_VERTEX_COUNT = 6 * 64;
    }

    Result<std::unique_ptr<SurfaceCacheDebugViewPass>> SurfaceCacheDebugViewPass::Create(
        Rhi::Device& device, const Rhi::RootSignature& root, Rhi::ShaderCompiler& compiler,
        const std::filesystem::path& shader_directory, Rhi::Format output_format)
    {
        Rhi::GraphicsPipelineOptions options;
        options.double_sided = true;
        auto pipeline =
            CreatePipeline(device, root, compiler, shader_directory / "DebugView.hlsl", output_format, options);
        if (!pipeline)
        {
            return std::unexpected(pipeline.error());
        }
        auto ray_pipeline =
            CreatePipeline(device, root, compiler, shader_directory / "RayVisualization.hlsl", output_format, options);
        if (!ray_pipeline)
        {
            return std::unexpected(ray_pipeline.error());
        }
        std::unique_ptr<SurfaceCacheDebugViewPass> self(new SurfaceCacheDebugViewPass());
        self->pipeline = std::move(*pipeline);
        self->ray_pipeline = std::move(*ray_pipeline);
        return self;
    }

    SurfaceCacheDebugViewPass::~SurfaceCacheDebugViewPass() = default;

    void SurfaceCacheDebugViewPass::AddPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle output,
                                            DeferredPassData& data, PostProcessViewState& post, SurfaceCache& cache,
                                            SurfaceCacheDebugView view) const
    {
        const uint32_t mode = ToShaderMode(view);
        if (mode == 0)
        {
            return;
        }
        DeferredPassData* d = &data;
        PostProcessViewState* s = &post;
        SurfaceCache* c = &cache;
        const Rhi::GraphicsPipelineState* pso = this->pipeline.get();
        graph.AddPass(
            "SurfaceCacheDebugView",
            [d, output](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(d->targets.depth);
                builder.Read(d->targets.gbuffer[2]);
                builder.Write(output);
            },
            [d, s, c, pso, output, mode](RenderGraph::RenderGraphContext& context) {
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*d->heap);
                commands.SetPipeline(*d->root, *pso, context.GetTexture(output));
                if (s->output_width != 0)
                {
                    commands.SetViewportAndScissorRect(s->output_x, s->output_y, s->output_width, s->output_height);
                }
                else
                {
                    commands.SetViewportAndScissor(s->width, s->height);
                }
                // 実行のときに読む（キャッシュの定数は SurfaceCacheSceneUpdate のパスの Prepare
                // で今のフレームになる）。
                const SurfaceCachePassConstants& from = c->GetConstants();
                SurfaceCacheResolveConstants constants;
                constants.depth_srv = context.GetSrvIndex(d->targets.depth);
                constants.normal_srv = context.GetSrvIndex(d->targets.gbuffer[2]);
                constants.patch_table_uav = from.patch_table_uav;
                constants.frame_ring_index = d->ring_index;
                constants.frame_ring_offset = d->frame_offset;
                constants.camera_position[0] = from.camera_position[0];
                constants.camera_position[1] = from.camera_position[1];
                constants.camera_position[2] = from.camera_position[2];
                constants.clipmap_size = from.clipmap_size;
                // DebugView.hlsl の debug_mode、debug_frame_index、debug_encode_srgb。
                constants.step = mode;
                constants.history_valid = from.frame_index;
                constants.output_uav = d->encode_srgb ? 1u : 0u;
                commands.SetRootConstants(std::span<const uint32_t>(reinterpret_cast<const uint32_t*>(&constants),
                                                                    sizeof(constants) / sizeof(uint32_t)));
                commands.Draw(3);
            });
    }

    void SurfaceCacheDebugViewPass::AddRayPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle output,
                                               DeferredPassData& data, PostProcessViewState& post, SurfaceCache& cache,
                                               const SurfaceCacheDebugSettings& settings) const
    {
        if (!settings.ray_visualization)
        {
            return;
        }
        const uint32_t selected = PackPair(static_cast<uint32_t>(std::max(settings.selected_pixel_x, 0)),
                                           static_cast<uint32_t>(std::max(settings.selected_pixel_y, 0)));
        DeferredPassData* d = &data;
        PostProcessViewState* s = &post;
        SurfaceCache* c = &cache;
        const Rhi::GraphicsPipelineState* pso = this->ray_pipeline.get();
        graph.AddPass(
            "SurfaceCacheRayVisualization",
            [d, output](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(d->targets.depth);
                builder.Read(d->targets.gbuffer[2]);
                builder.Write(output);
            },
            [d, s, c, pso, output, selected](RenderGraph::RenderGraphContext& context) {
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*d->heap);
                commands.SetPipeline(*d->root, *pso, context.GetTexture(output));
                uint32_t x = 0;
                uint32_t y = 0;
                uint32_t width = s->width;
                uint32_t height = s->height;
                if (s->output_width != 0)
                {
                    x = s->output_x;
                    y = s->output_y;
                    width = s->output_width;
                    height = s->output_height;
                    commands.SetViewportAndScissorRect(x, y, width, height);
                }
                else
                {
                    commands.SetViewportAndScissor(width, height);
                }
                // Trace と同じ定数（乱数と TraceClosest を共有する）。使わない欄に表示の値を入れる
                // （RayVisualization.hlsl の ray_depth_srv などの #define と同じ並び）。
                SurfaceCachePassConstants constants = c->GetConstants();
                constants.counter_uav = context.GetSrvIndex(d->targets.depth);
                constants.update_list_uav = context.GetSrvIndex(d->targets.gbuffer[2]);
                constants.sample_buffer_srv = d->ring_index;
                constants.sample_total = d->frame_offset;
                constants.mode = selected;
                constants.light_count = PackPair(x, y);
                constants.light_table_index = PackPair(width, height);
                constants.patch_budget = d->encode_srgb ? 1u : 0u;
                commands.SetRootConstants(std::span<const uint32_t>(reinterpret_cast<const uint32_t*>(&constants),
                                                                    sizeof(constants) / sizeof(uint32_t)));
                commands.Draw(RAY_VERTEX_COUNT);
            });
    }
}
