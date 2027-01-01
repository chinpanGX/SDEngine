#include "Runtime/App/DebugTools.h"

#include <format>
#include <string>

#include "Core/Log.h"
#include "RenderGraph/MemoryPanel.h"
#include "RenderPipeline/Debug/DisplayStatsPanel.h"
#include "RenderPipeline/Debug/VolumeDebugPanel.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheDebugPanel.h"
#include "Runtime/App/AppCommon.h"
#include "Runtime/App/EditorConnection.h"
#include "Runtime/App/GraphicsContext.h"
#include "Runtime/App/SceneSource.h"
#include "Runtime/RenderExtractSystem.h"
#include "Scene/EntityInfo.h"

namespace SDEngine::App
{
    VolumeDebugPanelReset::~VolumeDebugPanelReset()
    {
        RenderPipeline::SetVolumeDebugPanelSource({});
    }

    LatencyObserverReset::~LatencyObserverReset()
    {
        receiver.SetCommandAppliedObserver({});
    }

    PassTimingPanelReset::~PassTimingPanelReset()
    {
        RenderGraph::SetPassTimingPanelSource(nullptr);
        RenderPipeline::SetSurfaceCacheDebugPanelTimingSource(nullptr);
    }

    DisplayStatsPanelReset::~DisplayStatsPanelReset()
    {
        RenderPipeline::SetDisplayStatsPanelSource(nullptr);
    }

    Result<std::unique_ptr<DebugTools>, int32_t> DebugTools::Create(const CommandLineOptions& options,
                                                                    SceneSource& scene, EditorConnection& connection,
                                                                    GraphicsContext& graphics)
    {
        auto created = std::make_unique<DebugTools>(scene.sync_receiver);
        DebugTools& debug = *created;
        if (connection.editor)
        {
            if (!connection.editor->SendRuntimeReady({.adapter = std::string(graphics.device->GetAdapterName()),
                                                      .dxr_tier = "",
                                                      .debug_layer = graphics.enable_debug_layer,
                                                      .agility_sdk = graphics.agility_sdk}))
            {
                LogError("RuntimeReady を送れない");
            }
            debug.pix_service.emplace(graphics.pix_capture, GetCapturesDirectory(options), MakeSendFn(connection));
            debug.pix_service->SendStatus();
            connection.editor->StartHeartbeat();
            debug.play_values_sender.emplace(MakeSendFn(connection));
            debug.play_hierarchy_sender.emplace(MakeSendFn(connection));
            debug.play_entity_sender.emplace(MakeSendFn(connection));
            debug.ui_driven_rect_sender.emplace(MakeSendFn(connection));
            debug.stats_sender.emplace(
                [&connection](std::string_view json) { static_cast<void>(connection.editor->SendJson(json)); });
        }

        RenderGraph::SetMemoryPanelSources(graphics.device.get(), nullptr);
        RenderPipeline::SetVolumeDebugPanelSource(
            {.scene = &GetRenderExtractContext().scene,
             .default_profile_provider = [&scene]() -> const RenderPipeline::VolumeProfile* {
                 return scene.default_volume_profile ? &*scene.default_volume_profile : nullptr;
             },
             .entity_name = [&scene](const Guid& guid) -> std::string_view {
                 const auto entity = scene.scene_holder.Get().FindEntity(guid);
                 return entity && entity->Has<Scene::EntityInfo>()
                            ? std::string_view(entity->Read<Scene::EntityInfo>().name)
                            : std::string_view();
             },
             .on_definition_changed = [&debug] { debug.debug_panels.MarkChanged(); }});
        // --debug-overlay なら、最初からゲーム画面に Rendering Debugger を重ねる。
        debug.debug_overlay.SetVisible(options.debug_overlay);
        if (connection.editor)
        {
            debug.debug_service.emplace(debug.debug_panels, MakeSendFn(connection));
            debug.frame_capture.emplace(MakeSendFn(connection));
        }
        // 遅れの測定（--measure-latency）。
        if (options.measure_latency_path)
        {
            debug.latency.emplace(*options.measure_latency_path, graphics.frames->GetFrameCount());
            scene.sync_receiver.SetCommandAppliedObserver(
                [&debug](int32_t seq, int32_t applied_frame, std::string_view type) {
                    debug.latency->OnCommandApplied(seq, applied_frame, type);
                });
        }
        debug.frame_graph.SetBarrierMode(graphics.barrier_mode);
        debug.frame_graph.SetAsyncComputeEnabled(graphics.async_compute);
        if (connection.editor)
        {
            debug.render_graph_sender.emplace(MakeSendFn(connection));
        }
        RenderGraph::SetPassTimingPanelSource(&debug.pass_timing_averager);
        RenderPipeline::SetSurfaceCacheDebugPanelTimingSource(&debug.pass_timing_averager);
        RenderPipeline::SetDisplayStatsPanelSource(&debug.frame_stats);
        return created;
    }
} // namespace SDEngine::App
