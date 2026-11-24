#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <vector>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <thread>

#include <windows.h>

#include <nlohmann/json.hpp>

#include "Asset/AssetRegistry.h"
#include "Asset/TextureReloader.h"
#include "Asset/GltfImporter.h"
#include "Asset/ImageFile.h"
#include "Core/Assert.h"
#include "Core/DebugPanel.h"
#include "Core/FrameStats.h"
#include "Core/Log.h"
#include "Core/ProcessMemory.h"
#include "Core/TaskScheduler.h"
#include "Core/Reflection/SchemaWriter.h"
#include "Core/TerminateHandler.h"
#include "Core/Window.h"
#include "EditorLink/ChildWindowSurface.h"
#include "EditorLink/DebugPanelService.h"
#include "RenderPipeline/Debug/DisplayStatsPanel.h"
#include "RenderPipeline/Debug/MaterialLightingDebugPanels.h"
#include "RenderPipeline/Debug/VolumeDebugPanel.h"
#include "EditorLink/EditorLifetime.h"
#include "EditorLink/EditorSession.h"
#include "EditorLink/RenderGraphSnapshotSender.h"
#include "EditorLink/Protocol/Messages.h"
#include "EditorLink/Protocol/ProtocolWriter.h"
#include "EditorLink/FaultInjector.h"
#include "EditorLink/FrameCaptureService.h"
#include "EditorLink/PixCaptureService.h"
#include "EditorLink/NodeTreeService.h"
#include "EditorLink/GizmoController.h"
#include "EditorLink/Picking.h"
#include "EditorLink/StatsSender.h"
#include "EditorLink/SelectionBounds.h"
#include "EditorLink/ViewCameraService.h"
#include "EditorLink/ViewHost.h"
#include "RenderPipeline/Volume/VolumeProfileDigest.h"
#include "RenderPipeline/Volume/VolumeProfileLoader.h"
#include "EditorLink/Sync/SyncReceiver.h"
#include "Runtime/LatencyMeasurement.h"
#include "RenderGraph/GpuTimer.h"
#include "RenderGraph/MemoryPanel.h"
#include "RenderGraph/PassTimingAverager.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/GpuMarkers.h"
#include "RenderHardwareInterface/AgilitySdk.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/MemoryAllocator.h"
#include "RenderHardwareInterface/PipelineCache.h"
#include "RenderHardwareInterface/PixCapture.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/SwapChain.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/EditorOverlay/EditorOverlay.h"
#include "RenderPipeline/EditorPasses/IdBufferPass.h"
#include "RenderPipeline/EditorPasses/PickReadback.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/GuidTextureTable.h"
#include "RenderPipeline/ShaderHotReload.h"
#include "Scene/PlayController.h"
#include "Scene/EntityInfo.h"
#include "Scene/Scene.h"
#include "Scene/SceneHolder.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "RenderPipeline/DeferredRenderer.h"
#include "Asset/MaterialLoader.h"
#include "RenderPipeline/RenderPipelineAsset.h"
#include "Asset/RenderPipelineAssetLoader.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/RenderView.h"
#include "RenderPipeline/EditorMeshRenderer.h"
#include "RenderPipeline/TextureUploader.h"
#include "Runtime/CommandLine.h"
#include "Runtime/ExitCodes.h"
#include "Runtime/ImageComparison.h"
#include "Runtime/ModelLibrary.h"
#include "Runtime/RenderExtractSystem.h"
#include "Runtime/TestScenes.h"
#include "Runtime/VariantComparison.h"
#include "Runtime/App/AppCommon.h"
#include "Runtime/App/SceneViewTools.h"
#include "Runtime/App/FrameSetup.h"

namespace SDEngine::App
{
    // 今のフレームの描画の構成（クリア → シーン。バックバッファへ描く）を、Render Graph に宣言して Compile する。
    // 描画の実行はまだ Render Graph を通していない（RenderPipeline の要件で置き換える）ので、execute は空。
    // Render Graph Viewer（FR-DBG-04）へグラフの情報を送る元にする（FR-RG-06）。
    // with_picking のときは、クリック選択（FR-SV-04）の ID バッファの描画と読み戻しを、Editor Overlay の前に足す
    // （ID テクスチャへの書き込み → 読み戻しの読み取り。FR-RG-01、D-RND-10）。
    void DeclareFrameStructure(SDEngine::RenderGraph::RenderGraph& graph,
                               const SDEngine::RenderHardwareInterface::Texture& back_buffer, bool with_picking)
    {
        namespace Rg = SDEngine::RenderGraph;
        graph.Reset();
        const Rg::TextureHandle output = graph.ImportTexture(
            "BackBuffer",
            {.width = back_buffer.GetWidth(), .height = back_buffer.GetHeight(), .format = back_buffer.GetFormat()});
        graph.AddPass(
            "Clear", [output](Rg::RenderGraphBuilder& builder) { builder.Write(output); },
            [](Rg::RenderGraphContext&) {});
        graph.AddPass(
            "Scene", [output](Rg::RenderGraphBuilder& builder) { builder.Write(output); },
            [](Rg::RenderGraphContext&) {});
        if (with_picking)
        {
            const Rg::TextureHandle ids =
                graph.ImportTexture("IdBuffer", {.width = back_buffer.GetWidth(),
                                                 .height = back_buffer.GetHeight(),
                                                 .format = SDEngine::RenderHardwareInterface::Format::R32Uint});
            const Rg::TextureHandle pick_result = graph.ImportTexture(
                "PickResult", {.width = 1, .height = 1, .format = SDEngine::RenderHardwareInterface::Format::R32Uint});
            graph.AddPass(
                "IdBuffer", [ids](Rg::RenderGraphBuilder& builder) { builder.Write(ids); },
                [](Rg::RenderGraphContext&) {});
            graph.AddPass(
                "PickReadback",
                [ids, pick_result](Rg::RenderGraphBuilder& builder) {
                    builder.Read(ids);
                    builder.Write(pick_result);
                },
                [](Rg::RenderGraphContext&) {});
            graph.AddPass(
                "EditorOverlay", [output](Rg::RenderGraphBuilder& builder) { builder.Write(output); },
                [](Rg::RenderGraphContext&) {});
        }
        graph.Compile();
    }

    // スワップチェーンの大きさが変わったら、深度も同じ大きさで作り直す。まだ作っていなければ何もしない。
    // GPU が使い終えてから放す。
    SDEngine::Result<void> EnsureDepthSize(SDEngine::RenderHardwareInterface::Device& device,
                                           SDEngine::RenderHardwareInterface::FrameResources& frames,
                                           std::unique_ptr<SDEngine::RenderHardwareInterface::Texture>& depth,
                                           const SDEngine::RenderHardwareInterface::Texture& back_buffer)
    {
        if (!depth || (depth->GetWidth() == back_buffer.GetWidth() && depth->GetHeight() == back_buffer.GetHeight()))
        {
            return {};
        }
        if (const auto idle = frames.WaitIdle(); !idle)
        {
            return std::unexpected(idle.error());
        }
        auto created = SDEngine::RenderHardwareInterface::Texture::CreateDepthStencil(device, back_buffer.GetWidth(),
                                                                                      back_buffer.GetHeight());
        if (!created)
        {
            return std::unexpected(created.error());
        }
        depth = std::move(*created);
        return {};
    }
} // namespace SDEngine::App
