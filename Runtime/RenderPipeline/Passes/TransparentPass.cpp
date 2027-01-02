#include "pch.h"

#include "RenderPipeline/Passes/TransparentPass.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "RenderGraph/RenderGraphBuilder.h"
#include "RenderGraph/RenderGraphContext.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/AerialPerspectiveLut.h"
#include "RenderPipeline/AtmosphereLuts.h"
#include "RenderPipeline/Particles/ParticleRenderer.h"
#include "RenderPipeline/Passes/ClusteredLightCullingPass.h"
#include "RenderPipeline/Toon/ToonDebugView.h"
#include "RenderPipeline/UI/UiDrawList.h"
#include "RenderPipeline/UI/UiRenderer.h"

namespace SDEngine::RenderPipeline
{
    TransparentDrawItem MakeUiCanvasDrawItem(const UiWorldCanvasItem& canvas, uint32_t ui_canvas,
                                             const Float3& camera_position, uint32_t order) noexcept
    {
        const float dx = canvas.center.x - camera_position.x;
        const float dy = canvas.center.y - camera_position.y;
        const float dz = canvas.center.z - camera_position.z;
        TransparentDrawItem item;
        item.sort_distance = std::sqrt(dx * dx + dy * dy + dz * dz);
        item.order = order;
        item.sorting_order = canvas.sorting_order;
        item.ui_canvas = ui_canvas;
        return item;
    }

    void SortTransparentBackToFront(std::span<TransparentDrawItem> items)
    {
        // std::sort は確保しない。order を最後の鍵にして、同じ距離の並びを決める。
        std::sort(items.begin(), items.end(), [](const TransparentDrawItem& a, const TransparentDrawItem& b) {
            // 第 1 の鍵は Canvas の Sort Order。メッシュと粒は 0 なので、メッシュと粒だけなら順は変わらない。
            if (a.sorting_order != b.sorting_order)
            {
                return a.sorting_order < b.sorting_order;
            }
            // 次は renderQueueOffsetNumber（小さいほど先）。その次に距離。
            if (a.queue_offset != b.queue_offset)
            {
                return a.queue_offset < b.queue_offset;
            }
            if (a.sort_distance != b.sort_distance)
            {
                return a.sort_distance > b.sort_distance;
            }
            return a.order < b.order;
        });
    }

    void AddTransparentPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle depth, DeferredPassData& data)
    {
        namespace Rhi = RenderHardwareInterface;
        DeferredPassData* pass_data = &data;
        graph.AddPass(
            "Transparent",
            [depth, pass_data](RenderGraph::RenderGraphBuilder& builder) {
                // Scene Color は Deferred Lighting が作ったものに、重ねて描く。深度は読むだけだが、描画先の DSV
                // （書き込みの状態）で結ぶ（GBuffer と同じ。PSO は深度に書かない）。
                builder.Write(pass_data->scene_color);
                builder.Write(depth, RenderGraph::Access::DepthWrite);
                ReadLightingInputs(builder, *pass_data);
                if (pass_data->particle_depth.IsValid())
                {
                    builder.Read(pass_data->particle_depth);
                }
            },
            [pass_data](RenderGraph::RenderGraphContext& context) {
                const DeferredPassData& d = *pass_data;
                if (d.transparent_draws.empty())
                {
                    return;
                }
                Rhi::CommandList& commands = context.GetCommandList();
                Rhi::Texture& scene_color = context.GetTexture(d.scene_color);
                Rhi::Texture& depth_texture = context.GetTexture(d.targets.depth);
                commands.SetDescriptorHeaps(*d.heap);
                commands.SetViewportAndScissor(d.width, d.height);
                const uint32_t particle_depth_index =
                    d.particle_depth.IsValid() ? context.GetSrvIndex(d.particle_depth) : 0u;
                const Rhi::GraphicsPipelineState* current = nullptr;
                for (const TransparentDrawItem& item : d.transparent_draws)
                {
                    if (item.ui_canvas != TransparentDrawItem::NO_UI_CANVAS)
                    {
                        d.ui_renderer->DrawWorldCanvas(commands, item.ui_canvas, d.frame_offset, scene_color,
                                                       depth_texture);
                        // UI が自分の PSO を結んだので、次のメッシュか粒に結び直させる。
                        current = nullptr;
                        continue;
                    }
                    // OutlineOnlyは、トゥーンの本体（MToon の BLEND）を描かない。
                    if (item.toon && d.toon_debug_view == static_cast<uint32_t>(ToonDebugViewMode::OutlineOnly))
                    {
                        continue;
                    }
                    const int double_sided = item.draw.double_sided ? 1 : 0;
                    const Rhi::GraphicsPipelineState* wanted =
                        item.particle_blend ? &d.particle_renderer->GetPipeline(
                                                  *item.particle_blend, item.draw.double_sided, item.particle_lit)
                        : item.toon         ? d.toon_transparent[double_sided][item.depth_write ? 1 : 0].get()
                                            : d.transparent[double_sided].get();
                    if (wanted != current)
                    {
                        commands.SetPipeline(*d.root, *wanted, scene_color, depth_texture);
                        current = wanted;
                    }
                    const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values = {
                        item.draw.vertex_index,
                        item.draw.index_index,
                        d.ring_index,
                        d.frame_offset,
                        item.draw.object_offset,
                        d.cluster_culler->GetSrvIndex(),
                        d.cluster_constants_offset,
                        d.punctual_lights_offset,
                        d.shadow_offset,
                        item.toon ? d.toon_debug_view : 0u,
                        item.draw.previous_vertex_index,
                        d.atmosphere_luts->GetSh9().GetUavIndex(),
                        d.atmosphere_luts->GetPrefilter().GetUavIndex(),
                        d.atmosphere_luts->GetDfg().GetUavIndex(),
                        d.reflection_probes->GetProbeSrvIndex(),
                        d.aerial_perspective_enabled ? d.aerial_perspective_lut->GetLut().GetUavIndex()
                                                     : AerialPerspectiveSettings::NO_LUT,
                        item.particle_blend ? particle_depth_index : 0u};
                    commands.SetRootConstants(std::span<const uint32_t>(values));
                    commands.Draw(item.draw.index_count);
                }
            });
    }
}
