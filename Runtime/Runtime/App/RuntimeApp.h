#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "Asset/AssetRegistry.h"
#include "Asset/TextureReloader.h"
#include "Core/DebugPanel.h"
#include "Core/FrameStats.h"
#include "Core/Window.h"
#include "EditorLink/ChildWindowSurface.h"
#include "EditorLink/DebugPanelService.h"
#include "EditorLink/EditorLifetime.h"
#include "EditorLink/EditorSession.h"
#include "EditorLink/FaultInjector.h"
#include "EditorLink/FrameCaptureService.h"
#include "EditorLink/GizmoController.h"
#include "EditorLink/NodeTreeService.h"
#include "EditorLink/PixCaptureService.h"
#include "EditorLink/Picking.h"
#include "EditorLink/Protocol/Messages.h"
#include "EditorLink/Protocol/ProtocolWriter.h"
#include "EditorLink/SelectionBounds.h"
#include "EditorLink/RenderGraphSnapshotSender.h"
#include "EditorLink/StatsSender.h"
#include "EditorLink/Sync/SyncReceiver.h"
#include "EditorLink/ViewCameraService.h"
#include "EditorLink/ViewHost.h"
#include "RenderGraph/GpuTimer.h"
#include "RenderGraph/PassTimingAverager.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderHardwareInterface/BarrierMode.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/PipelineCache.h"
#include "RenderHardwareInterface/PixCapture.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/SwapChain.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/GuidTextureTable.h"
#include "RenderPipeline/RenderPipelineAsset.h"
#include "RenderPipeline/ShaderHotReload.h"
#include "RenderPipeline/TextureUploader.h"
#include "RenderPipeline/Volume/VolumeProfileLoader.h"
#include "Runtime/App/SceneView.h"
#include "Runtime/CommandLine.h"
#include "Runtime/LatencyMeasurement.h"
#include "Scene/PlayController.h"
#include "Scene/SceneHolder.h"
#include "Scene/SystemRunner.h"

namespace SDEngine::App
{
    // 通常の起動（エディタにつなぐか、単体の窓）の全体。--emit-protocol と --scene はここへ入る前に分ける。
    int32_t RunRuntime(const CommandLineOptions& options);

    // Runtime.exe の通常の起動で作るものの持ち主。メンバーの宣言の順が、作る順で、壊す順の逆になる
    // （device と frames より後に作るものは、先に壊れる）。メンバー関数は、起動の節ごとに分けてある。
    // std::optional<int32_t> を返す関数は、値があれば、その終了コードで終える。
    class RuntimeApp
    {
      public:
        explicit RuntimeApp(const CommandLineOptions& options);
        RuntimeApp(const RuntimeApp&) = delete;
        RuntimeApp& operator=(const RuntimeApp&) = delete;

        std::optional<int32_t> InitProject();
        std::optional<int32_t> ConnectEditor();
        std::optional<int32_t> CreateWindowAndDevice();
        std::optional<int32_t> CreateEditorServices();
        std::optional<int32_t> CreateGraphics();
        void StartEditorServices();
        std::optional<int32_t> SetupScene();
        std::optional<int32_t> RunLoop();
        int32_t Shutdown();

      private:
        using Clock = std::chrono::steady_clock;

        // グローバルな表示元の解除は、宣言の寿命の終わりに行う（下のメンバーの位置で、壊す順が決まる）。
        struct VolumeDebugPanelReset
        {
            ~VolumeDebugPanelReset();
        };
        struct LatencyObserverReset
        {
            EditorLink::SyncReceiver& receiver;

            ~LatencyObserverReset();
        };
        struct PassTimingPanelReset
        {
            ~PassTimingPanelReset();
        };
        struct DisplayStatsPanelReset
        {
            ~DisplayStatsPanelReset();
        };
        struct MaterialLightingPanelReset
        {
            ~MaterialLightingPanelReset();
        };
        struct DocumentEditHandlerReset
        {
            EditorLink::SyncReceiver& receiver;

            ~DocumentEditHandlerReset();
        };
        struct ExtractContextReset
        {
            ~ExtractContextReset();
        };
        // Material の編集（DocPatch / DocSet。FR-INS-08）。MaterialCache は描画ループの中で遅れて作るので、まだ無い間の
        // 編集は、順番を保ったまま溜めて、作った直後に流す。
        struct PendingMaterialEdit
        {
            Asset::AssetGuid guid;
            std::string path;
            nlohmann::json value;
            std::string yaml;
            bool is_set = false;
        };

        // エディタへ送る道具。各サービスに渡す。this を持つので、RuntimeApp は動かさない。
        auto SendFn()
        {
            return [this](const EditorLink::Envelope& envelope) { static_cast<void>(editor->Send(envelope)); };
        }
        Bounds SelectionBounds();
        void DispatchEditorMessage(const EditorLink::Envelope& envelope);
        RenderHardwareInterface::SwapChain& ActiveSwapChain();
        bool ApplyMaterialEdit(const PendingMaterialEdit& edit);
        bool QueueMaterialEdit(PendingMaterialEdit edit);
        void ReloadDefaultVolumeProfile();
        void InstallDebugPanelSources();
        void InstallDocumentEditHandlers();
        bool ProcessEditor(Clock::time_point frame_start);
        void ApplyPipelineAssetChange();
        std::optional<int32_t> RenderFrame(Clock::time_point frame_start);
        std::optional<int32_t> RecordCommands(RenderHardwareInterface::CommandList& commands,
                                              RenderHardwareInterface::Texture& back_buffer);
        std::optional<int32_t> DrawSceneView(RenderHardwareInterface::CommandList& commands,
                                             RenderHardwareInterface::Texture& back_buffer);
        std::optional<int32_t> CreateSceneRenderer(RenderHardwareInterface::Texture& back_buffer);
        std::optional<int32_t> ExecuteSceneGraph(RenderHardwareInterface::CommandList& commands,
                                                 RenderHardwareInterface::Texture& back_buffer);
        void DrawEditorOverlay(RenderHardwareInterface::Texture& back_buffer,
                               const EditorLink::ViewOptions& view_options);
        void RecordCapture(RenderHardwareInterface::CommandList& commands,
                           RenderHardwareInterface::Texture& back_buffer);
        void UpdateStats(Clock::time_point frame_start);

        const CommandLineOptions& options;
        std::optional<Scene::SystemRunner> system_runner;
        Asset::AssetRegistry asset_registry;
        std::optional<std::filesystem::path> project_directory;
        RenderPipeline::RenderPipelineAsset render_pipeline_asset;
        std::optional<RenderPipeline::VolumeProfile> default_volume_profile;
        uint64_t applied_pipeline_revision = 0;
        Scene::SceneHolder scene_holder{std::make_unique<Scene::Scene>()};
        EditorLink::SyncReceiver sync_receiver{scene_holder};
        std::optional<EditorLink::FaultInjector> fault_injector;
        Scene::PlayController play_controller;
        std::unique_ptr<EditorLink::EditorSession> editor;
        EditorLink::EditorLifetime editor_lifetime;
        bool embedded = false;
        std::unique_ptr<Window> window;
        RenderHardwareInterface::PixCapture pix_capture;
        bool enable_debug_layer = false;
        std::unique_ptr<RenderHardwareInterface::Device> device;
        std::string agility_sdk;
        std::unique_ptr<RenderHardwareInterface::SwapChain> swap_chain;
        std::optional<EditorLink::Picking> picking;
        std::optional<EditorLink::NodeTreeService> node_tree_service;
        ModelLibrary* gizmo_models = nullptr;
        std::optional<EditorLink::GizmoController> gizmo;
        std::optional<EditorLink::ViewCameraService> camera_service;
        std::optional<EditorLink::ChildWindowSurface> view_surface;
        std::optional<EditorLink::ViewHost> view_host;
        std::unique_ptr<RenderHardwareInterface::FrameResources> frames;
        RenderHardwareInterface::BarrierMode barrier_mode = RenderHardwareInterface::BarrierMode::Enhanced;
        std::unique_ptr<RenderGraph::GpuTimer> gpu_timer;
        std::unique_ptr<RenderHardwareInterface::DescriptorHeap> heap;
        std::unique_ptr<RenderHardwareInterface::RootSignature> root;
        std::optional<RenderHardwareInterface::PipelineCache> pipeline_cache;
        RenderHardwareInterface::PipelineHandle pipeline;
        std::unique_ptr<RenderPipeline::ShaderHotReload> hot_reload;
        std::optional<RenderPipeline::TextureUploader> asset_textures;
        std::optional<RenderPipeline::GuidTextureTable> guid_textures;
        std::unique_ptr<Asset::TextureReloader> texture_reloader;
        std::optional<EditorLink::PixCaptureService> pix_service;
        std::optional<EditorLink::StatsSender> stats_sender;
        DebugPanels debug_panels;
        VolumeDebugPanelReset volume_debug_panel_reset;
        std::optional<EditorLink::DebugPanelService> debug_service;
        std::optional<EditorLink::FrameCaptureService> frame_capture;
        std::unique_ptr<RenderHardwareInterface::ReadbackBuffer> capture_readback;
        std::optional<LatencyMeasurement> latency;
        LatencyObserverReset latency_observer_reset{sync_receiver};
        RenderGraph::RenderGraph frame_graph;
        std::optional<EditorLink::RenderGraphSnapshotSender> render_graph_sender;
        RenderGraph::PassTimingAverager pass_timing_averager{60};
        PassTimingPanelReset pass_timing_panel_reset;
        FrameStats frame_stats;
        uint64_t last_gpu_timings_frame = 0;
        float latest_gpu_milliseconds = 0.0f;
        bool has_gpu_milliseconds = false;
        DisplayStatsPanelReset display_stats_panel_reset;
        bool gltf_mode = false;
        std::optional<SceneView> scene_view;
        MaterialLightingPanelReset material_lighting_panel_reset;
        std::vector<PendingMaterialEdit> pending_material_edits;
        DocumentEditHandlerReset document_edit_handler_reset{sync_receiver};
        ExtractContextReset extract_reset;
        uint32_t frame = 0;
        Clock::time_point previous_frame = Clock::now();
        // エディタに接続を断られたとき（HelloReject）に入る。後片付けをして、この終了コードで終わる（FR-EDT-16）。
        std::optional<int32_t> exit_request;
        // 1 フレームのあいだだけ持つもの。
        std::vector<std::string> reloaded_guids;
        bool capture_in_flight = false;
    };
} // namespace SDEngine::App
