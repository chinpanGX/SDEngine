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
#include "Runtime/App/SceneView.h"

namespace SDEngine::App
{
    // クリック選択の GPU の仕事。GPU が終えた読み戻しを受け取って Picking に返す（PollPicking。シーンを描く
    // かどうかによらず毎フレーム）。頼みがあれば、ID バッファを描いて 1 画素ずつ読み戻す（RenderPicking。シーンを描いた
    // あと、Editor Overlay より前）。ID バッファは、頼みがあるフレームだけ描く。
    void PollPicking(SDEngine::EditorLink::Picking& picking, SceneView& view)
    {
        if (!view.pick_readback)
        {
            return;
        }
        while (const auto result = view.pick_readback->Poll())
        {
            if (!result->is_depth)
            {
                if (result->succeeded)
                {
                    picking.Complete(result->tag, result->value, result->scene_id);
                }
                else
                {
                    // 読み戻せなかった。背景（0）として扱わず、捨てる（選択を変えない）。
                    picking.Cancel(result->tag);
                }
                continue;
            }
            const auto entry = std::ranges::find(view.depth_picks, result->tag, &SceneView::DepthPickEntry::id);
            if (entry == view.depth_picks.end() || !result->succeeded)
            {
                // 深度が読めなかった、または頼みの記録が無い。捨てる。
                if (entry != view.depth_picks.end())
                {
                    view.depth_picks.erase(entry);
                }
                picking.Cancel(result->tag);
                continue;
            }
            const SDEngine::EditorLink::DepthPickContext context = entry->context;
            view.depth_picks.erase(entry);
            picking.CompleteDepth(result->tag, result->depth, context);
        }
    }

    void CancelPendingPicks(SDEngine::EditorLink::Picking& picking)
    {
        while (const auto request = picking.TakePending())
        {
            picking.Cancel(request->id);
        }
    }

    void RenderPicking(SDEngine::EditorLink::Picking& picking, SceneView& view,
                       SDEngine::RenderHardwareInterface::Device& device,
                       SDEngine::RenderHardwareInterface::DescriptorHeap& heap,
                       SDEngine::RenderHardwareInterface::FrameResources& frames,
                       const SDEngine::RenderPipeline::RenderScene& scene, uint64_t scene_id,
                       const SDEngine::RenderHardwareInterface::Texture& back_buffer, float pivot_distance,
                       bool draw_icons, const SDEngine::RenderPipeline::UiDrawList* ui)
    {
        if (!picking.HasPending())
        {
            return;
        }
        if (view.pick_failed || !view.renderer)
        {
            CancelPendingPicks(picking);
            return;
        }
        if (!view.id_pass)
        {
            auto pass = SDEngine::RenderPipeline::IdBufferPass::Create(device, heap, frames);
            if (!pass)
            {
                view.pick_failed = true;
                SDEngine::LogError(
                    std::format("クリック選択の ID バッファを作れない（選べない）: {}", DescribeHresult(pass.error())));
                CancelPendingPicks(picking);
                return;
            }
            view.id_pass = std::move(*pass);
            view.pick_readback = std::make_unique<SDEngine::RenderPipeline::PickReadback>(device, frames);
        }
        if (!view.id_pass->Render(scene, view.library.GetGpuModels(), *view.renderer, back_buffer.GetWidth(),
                                  back_buffer.GetHeight(), draw_icons, ui))
        {
            CancelPendingPicks(picking);
            return;
        }
        while (const auto request = picking.TakePending())
        {
            const bool inside = request->x >= 0 && request->y >= 0;
            if (request->kind == SDEngine::EditorLink::PickRequestKind::Depth)
            {
                // 深度の読み戻し。カメラが無い（描いていない）ときは、何も写らないので、当たらなかったとして答える。
                if (!inside || !scene.camera ||
                    !view.pick_readback->RequestDepth(*view.id_pass->GetDepthTexture(),
                                                      static_cast<uint32_t>(request->x),
                                                      static_cast<uint32_t>(request->y), request->id))
                {
                    picking.Cancel(request->id);
                    continue;
                }
                const SDEngine::RenderPipeline::Camera& camera = scene.camera->camera;
                view.depth_picks.push_back({.id = request->id,
                                            .context = {.eye = camera.position,
                                                        .rotation = camera.rotation,
                                                        .fov_y = camera.fov_y,
                                                        .near_plane = camera.near_plane,
                                                        .far_plane = camera.far_plane,
                                                        .width = back_buffer.GetWidth(),
                                                        .height = back_buffer.GetHeight(),
                                                        .pivot_distance = pivot_distance}});
                continue;
            }
            if (!inside || !view.pick_readback->Request(*view.id_pass->GetTexture(), static_cast<uint32_t>(request->x),
                                                        static_cast<uint32_t>(request->y), request->id, scene_id))
            {
                picking.Cancel(request->id);
            }
        }
    }
} // namespace SDEngine::App
