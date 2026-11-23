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
    RuntimeApp::VolumeDebugPanelReset::~VolumeDebugPanelReset()
    {
        RenderPipeline::SetVolumeDebugPanelSource({});
    }

    RuntimeApp::LatencyObserverReset::~LatencyObserverReset()
    {
        receiver.SetCommandAppliedObserver({});
    }

    RuntimeApp::PassTimingPanelReset::~PassTimingPanelReset()
    {
        RenderGraph::SetPassTimingPanelSource(nullptr);
    }

    RuntimeApp::DisplayStatsPanelReset::~DisplayStatsPanelReset()
    {
        RenderPipeline::SetDisplayStatsPanelSource(nullptr);
    }

    RuntimeApp::MaterialLightingPanelReset::~MaterialLightingPanelReset()
    {
        RenderPipeline::SetMaterialDebugPanelSource(nullptr, 0);
        RenderPipeline::SetLightingDebugPanelSource(nullptr, 0, {});
    }

    RuntimeApp::DocumentEditHandlerReset::~DocumentEditHandlerReset()
    {
        receiver.SetDocumentEditHandlers({}, {});
    }

    RuntimeApp::ExtractContextReset::~ExtractContextReset()
    {
        RenderExtractContext& context = GetRenderExtractContext();
        context.models = nullptr;
        context.volume_profiles = nullptr;
        context.scene = {};
    }

    Bounds RuntimeApp::SelectionBounds()
    {
        return ComputeEditorSelectionBounds(scene_holder, scene_view ? &scene_view->library : nullptr);
    }

    RenderHardwareInterface::SwapChain& RuntimeApp::ActiveSwapChain()
    {
        return view_surface ? view_surface->GetActiveSwapChain() : *swap_chain;
    }

    std::optional<int32_t> RuntimeApp::CreateEditorServices()
    {
        if (!editor)
        {
            return std::nullopt;
        }
        // Scene は読み戻しのあいだに入れ替わることがあるので、頼んだときの ID と違えば引かない。
        picking.emplace(SendFn(), [this](uint64_t scene_id, uint32_t entity_index) -> std::optional<Guid> {
            if (scene_holder.Get().GetId() != scene_id)
            {
                return std::nullopt;
            }
            const auto entity = scene_holder.Get().FindEntityByPickId(entity_index);
            return entity ? std::optional<Guid>(entity->GetGuid()) : std::nullopt;
        });
        if (project_directory)
        {
            node_tree_service.emplace(SendFn(), asset_registry, *project_directory);
        }
        gizmo.emplace(
            SendFn(), [this]() -> Scene::Scene& { return scene_holder.Get(); },
            [this](const auto& ref) { return FindMeshLocalBounds(gizmo_models, ref); });
        camera_service.emplace(EditorLink::ViewCameraServiceOptions{.test_mode = options.test_mode}, SendFn(),
                               [this] { return SelectionBounds(); });
        if (embedded)
        {
            view_surface.emplace(*device, *swap_chain);
            view_host.emplace(*view_surface, SendFn());
            view_host->SetInputQueue(&camera_service->GetInputQueue());
        }
        // ギズモが先に入力を見る（FR-SV-05）。
        camera_service->SetInputObserver([this](const auto& event) {
            const auto& back_buffer = ActiveSwapChain().GetCurrentBackBuffer();
            const RenderPipeline::Camera camera = MakeSceneViewCamera(camera_service->GetCamera());
            const bool consumed =
                gizmo->ConsumesForPicking(event, camera, back_buffer.GetWidth(), back_buffer.GetHeight());
            gizmo->HandleInput(event);
            if (!consumed)
            {
                picking->HandleInput(event);
            }
        });
        return std::nullopt;
    }

    void RuntimeApp::StartEditorServices()
    {
        if (editor)
        {
            if (!editor->SendRuntimeReady({.adapter = std::string(device->GetAdapterName()),
                                           .dxr_tier = "",
                                           .debug_layer = enable_debug_layer,
                                           .agility_sdk = agility_sdk}))
            {
                LogError("RuntimeReady を送れない");
            }
            pix_service.emplace(pix_capture, GetCapturesDirectory(options), SendFn());
            pix_service->SendStatus();
            editor->StartHeartbeat();
            stats_sender.emplace([this](std::string_view json) { static_cast<void>(editor->SendJson(json)); });
        }
        InstallDebugPanelSources();
    }

    void RuntimeApp::InstallDebugPanelSources()
    {
        RenderGraph::SetMemoryPanelSources(device.get(), nullptr);
        RenderPipeline::SetVolumeDebugPanelSource(
            {.scene = &GetRenderExtractContext().scene,
             .default_profile_provider = [this]() -> const RenderPipeline::VolumeProfile* {
                 return default_volume_profile ? &*default_volume_profile : nullptr;
             },
             .entity_name = [this](const Guid& guid) -> std::string {
                 const auto entity = scene_holder.Get().FindEntity(guid);
                 return entity && entity->Has<Scene::EntityInfo>() ? entity->Read<Scene::EntityInfo>().name
                                                                   : std::string();
             },
             .on_definition_changed = [this] { debug_panels.MarkChanged(); }});
        if (editor)
        {
            debug_service.emplace(debug_panels, SendFn());
            frame_capture.emplace(SendFn());
        }
        // 遅れの測定（--measure-latency）。
        if (options.measure_latency_path)
        {
            latency.emplace(*options.measure_latency_path, frames->GetFrameCount());
            sync_receiver.SetCommandAppliedObserver([this](int32_t seq, int32_t applied_frame, std::string_view type) {
                latency->OnCommandApplied(seq, applied_frame, type);
            });
        }
        frame_graph.SetBarrierMode(barrier_mode);
        if (editor)
        {
            render_graph_sender.emplace(SendFn());
        }
        RenderGraph::SetPassTimingPanelSource(&pass_timing_averager);
        RenderPipeline::SetDisplayStatsPanelSource(&frame_stats);
    }
} // namespace SDEngine::App
