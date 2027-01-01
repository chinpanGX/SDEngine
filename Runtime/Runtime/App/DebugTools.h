#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "Runtime/CommandLine.h"
#include "Core/Result.h"
#include "Core/DebugPanel.h"
#include "Core/FrameStats.h"
#include "Core/Guid.h"
#include "EditorLink/DebugPanelService.h"
#include "EditorLink/FrameCaptureService.h"
#include "EditorLink/PixCaptureService.h"
#include "EditorLink/PlayEntitySender.h"
#include "EditorLink/PlayHierarchySender.h"
#include "EditorLink/PlayValuesSender.h"
#include "EditorLink/RenderGraphSnapshotSender.h"
#include "EditorLink/StatsSender.h"
#include "EditorLink/UiDrivenRectSender.h"
#include "EditorLink/Sync/SyncReceiver.h"
#include "RenderGraph/PassTimingAverager.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderPipeline/ImGui/DebugOverlay.h"
#include "Runtime/LatencyMeasurement.h"

namespace SDEngine::App
{
    struct EditorConnection;
    struct GraphicsContext;
    struct SceneSource;

    // グローバルな表示元の解除は、宣言の寿命の終わりに行う（メンバーの位置で、壊す順が決まる）。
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

    // デバッグと計測の道具（PIX、Stats、Rendering Debugger のパネル、CaptureFrame、--measure-latency、
    // Render Graph Viewer への送信、Display Stats）。GraphicsContext より後ろに置く（capture_readback は
    // frames より先に壊す）。
    struct DebugTools
    {
        explicit DebugTools(EditorLink::SyncReceiver& receiver) : latency_observer_reset{receiver}
        {
        }

        // エディタへ送るサービスと、パネルの表示元を入れる。RuntimeReady を送り、ハートビートを始める。
        static Result<std::unique_ptr<DebugTools>, int32_t> Create(const CommandLineOptions& options,
                                                                   SceneSource& scene, EditorConnection& connection,
                                                                   GraphicsContext& graphics);

        std::optional<EditorLink::PixCaptureService> pix_service;
        std::optional<EditorLink::StatsSender> stats_sender;
        std::optional<EditorLink::PlayValuesSender> play_values_sender;
        std::optional<EditorLink::PlayHierarchySender> play_hierarchy_sender;
        std::optional<EditorLink::PlayEntitySender> play_entity_sender;
        std::optional<EditorLink::UiDrivenRectSender> ui_driven_rect_sender;
        // 毎フレームの Time Of Day の探索で使う作業用の配列。確保を使い回す。
        std::vector<Guid> play_values_stack;
        DebugPanels debug_panels;
        // ゲーム画面に重ねる Rendering Debugger。Game View だけに描く。
        RenderPipeline::DebugOverlay debug_overlay{debug_panels};
        // debug_overlay が振り分けた、再生中の入力に渡す分。確保を使い回す。
        std::vector<InputEvent> overlay_play_input;
        VolumeDebugPanelReset volume_debug_panel_reset;
        std::optional<EditorLink::DebugPanelService> debug_service;
        std::optional<EditorLink::FrameCaptureService> frame_capture;
        std::unique_ptr<RenderHardwareInterface::ReadbackBuffer> capture_readback;
        std::optional<LatencyMeasurement> latency;
        LatencyObserverReset latency_observer_reset;
        RenderGraph::RenderGraph frame_graph;
        std::optional<EditorLink::RenderGraphSnapshotSender> render_graph_sender;
        RenderGraph::PassTimingAverager pass_timing_averager{60};
        PassTimingPanelReset pass_timing_panel_reset;
        FrameStats frame_stats;
        uint64_t last_gpu_timings_frame = 0;
        float latest_gpu_milliseconds = 0.0f;
        bool has_gpu_milliseconds = false;
        DisplayStatsPanelReset display_stats_panel_reset;
    };
} // namespace SDEngine::App
