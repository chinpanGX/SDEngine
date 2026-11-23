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
#include "Runtime/App/DebugTools.h"
#include "Runtime/App/EditorConnection.h"
#include "Runtime/App/GraphicsContext.h"
#include "Runtime/App/SceneSource.h"
#include "Runtime/App/SceneView.h"
#include "Runtime/App/SceneViewTools.h"
#include "Runtime/CommandLine.h"
#include "Runtime/LatencyMeasurement.h"
#include "Scene/PlayController.h"
#include "Scene/SceneHolder.h"
#include "Scene/SystemRunner.h"

namespace SDEngine::App
{
    // 通常の起動（エディタにつなぐか、単体の窓）の全体。--emit-protocol と --scene はここへ入る前に分ける。
    int32_t RunApp(const CommandLineOptions& options);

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

        // エディタへ送る道具。各サービスに渡す。this を持つので、RuntimeApp は動かさない。
        auto SendFn()
        {
            return
                [this](const EditorLink::Envelope& envelope) { static_cast<void>(connection.editor->Send(envelope)); };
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
        SceneSource scene;
        EditorConnection connection;
        GraphicsContext graphics;
        SceneViewTools view_tools;
        DebugTools debug{scene.sync_receiver};
        SceneRender render{scene.sync_receiver};
        uint32_t frame = 0;
        Clock::time_point previous_frame = Clock::now();
        // エディタに接続を断られたとき（HelloReject）に入る。後片付けをして、この終了コードで終わる（FR-EDT-16）。
        std::optional<int32_t> exit_request;
        // 1 フレームのあいだだけ持つもの。
        std::vector<std::string> reloaded_guids;
        bool capture_in_flight = false;
    };
} // namespace SDEngine::App
