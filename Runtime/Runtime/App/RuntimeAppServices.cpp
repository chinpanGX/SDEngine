#include "Runtime/App/RuntimeApp.h"

#include <format>

#include "Core/Log.h"
#include "RenderGraph/MemoryPanel.h"
#include "RenderPipeline/Debug/DisplayStatsPanel.h"
#include "RenderPipeline/Debug/MaterialLightingDebugPanels.h"
#include "RenderPipeline/Debug/VolumeDebugPanel.h"
#include "Runtime/App/AppCommon.h"
#include "Runtime/App/SceneViewTools.h"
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
    }

    DisplayStatsPanelReset::~DisplayStatsPanelReset()
    {
        RenderPipeline::SetDisplayStatsPanelSource(nullptr);
    }

    MaterialLightingPanelReset::~MaterialLightingPanelReset()
    {
        RenderPipeline::SetMaterialDebugPanelSource(nullptr, 0);
        RenderPipeline::SetLightingDebugPanelSource(nullptr, 0, {});
    }

    DocumentEditHandlerReset::~DocumentEditHandlerReset()
    {
        receiver.SetDocumentEditHandlers({}, {});
    }

    ExtractContextReset::~ExtractContextReset()
    {
        RenderExtractContext& context = GetRenderExtractContext();
        context.models = nullptr;
        context.volume_profiles = nullptr;
        context.scene = {};
    }

    Bounds RuntimeApp::SelectionBounds()
    {
        return ComputeEditorSelectionBounds(scene.scene_holder,
                                            render.scene_view ? &render.scene_view->library : nullptr);
    }

    RenderHardwareInterface::SwapChain& RuntimeApp::ActiveSwapChain()
    {
        return view_tools.view_surface ? view_tools.view_surface->GetActiveSwapChain() : *graphics.swap_chain;
    }

    std::optional<int32_t> RuntimeApp::CreateEditorServices()
    {
        if (!connection.editor)
        {
            return std::nullopt;
        }
        // Scene は読み戻しのあいだに入れ替わることがあるので、頼んだときの ID と違えば引かない。
        view_tools.picking.emplace(SendFn(), [this](uint64_t scene_id, uint32_t entity_index) -> std::optional<Guid> {
            if (scene.scene_holder.Get().GetId() != scene_id)
            {
                return std::nullopt;
            }
            const auto entity = scene.scene_holder.Get().FindEntityByPickId(entity_index);
            return entity ? std::optional<Guid>(entity->GetGuid()) : std::nullopt;
        });
        if (scene.project_directory)
        {
            view_tools.node_tree_service.emplace(SendFn(), scene.asset_registry, *scene.project_directory);
        }
        view_tools.gizmo.emplace(
            SendFn(), [this]() -> Scene::Scene& { return scene.scene_holder.Get(); },
            [this](const auto& ref) { return FindMeshLocalBounds(view_tools.gizmo_models, ref); });
        view_tools.camera_service.emplace(EditorLink::ViewCameraServiceOptions{.test_mode = options.test_mode},
                                          SendFn(), [this] { return SelectionBounds(); });
        if (connection.embedded)
        {
            view_tools.view_surface.emplace(*graphics.device, *graphics.swap_chain);
            view_tools.view_host.emplace(*view_tools.view_surface, SendFn());
            view_tools.view_host->SetInputQueue(&view_tools.camera_service->GetInputQueue());
        }
        // ギズモが先に入力を見る（FR-SV-05）。
        view_tools.camera_service->SetInputObserver([this](const auto& event) {
            const auto& back_buffer = ActiveSwapChain().GetCurrentBackBuffer();
            const RenderPipeline::Camera camera = MakeSceneViewCamera(view_tools.camera_service->GetCamera());
            const bool consumed =
                view_tools.gizmo->ConsumesForPicking(event, camera, back_buffer.GetWidth(), back_buffer.GetHeight());
            view_tools.gizmo->HandleInput(event);
            if (!consumed)
            {
                view_tools.picking->HandleInput(event);
            }
        });
        return std::nullopt;
    }

    void RuntimeApp::StartEditorServices()
    {
        if (connection.editor)
        {
            if (!connection.editor->SendRuntimeReady({.adapter = std::string(graphics.device->GetAdapterName()),
                                                      .dxr_tier = "",
                                                      .debug_layer = graphics.enable_debug_layer,
                                                      .agility_sdk = graphics.agility_sdk}))
            {
                LogError("RuntimeReady を送れない");
            }
            debug.pix_service.emplace(graphics.pix_capture, GetCapturesDirectory(options), SendFn());
            debug.pix_service->SendStatus();
            connection.editor->StartHeartbeat();
            debug.stats_sender.emplace(
                [this](std::string_view json) { static_cast<void>(connection.editor->SendJson(json)); });
        }
        InstallDebugPanelSources();
    }

    void RuntimeApp::InstallDebugPanelSources()
    {
        RenderGraph::SetMemoryPanelSources(graphics.device.get(), nullptr);
        RenderPipeline::SetVolumeDebugPanelSource(
            {.scene = &GetRenderExtractContext().scene,
             .default_profile_provider = [this]() -> const RenderPipeline::VolumeProfile* {
                 return scene.default_volume_profile ? &*scene.default_volume_profile : nullptr;
             },
             .entity_name = [this](const Guid& guid) -> std::string {
                 const auto entity = scene.scene_holder.Get().FindEntity(guid);
                 return entity && entity->Has<Scene::EntityInfo>() ? entity->Read<Scene::EntityInfo>().name
                                                                   : std::string();
             },
             .on_definition_changed = [this] { debug.debug_panels.MarkChanged(); }});
        if (connection.editor)
        {
            debug.debug_service.emplace(debug.debug_panels, SendFn());
            debug.frame_capture.emplace(SendFn());
        }
        // 遅れの測定（--measure-latency）。
        if (options.measure_latency_path)
        {
            debug.latency.emplace(*options.measure_latency_path, graphics.frames->GetFrameCount());
            scene.sync_receiver.SetCommandAppliedObserver(
                [this](int32_t seq, int32_t applied_frame, std::string_view type) {
                    debug.latency->OnCommandApplied(seq, applied_frame, type);
                });
        }
        debug.frame_graph.SetBarrierMode(graphics.barrier_mode);
        if (connection.editor)
        {
            debug.render_graph_sender.emplace(SendFn());
        }
        RenderGraph::SetPassTimingPanelSource(&debug.pass_timing_averager);
        RenderPipeline::SetDisplayStatsPanelSource(&debug.frame_stats);
    }
} // namespace SDEngine::App
