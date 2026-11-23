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

namespace SDEngine::App
{
    // CaptureFrame の依頼の絵（コピーを記録したフレームは、GPU が終えるまで待ってから読む）を、PNG に書いて答える。
    void WriteCapturedFrame(SDEngine::RenderHardwareInterface::FrameResources& frames,
                            const SDEngine::RenderHardwareInterface::ReadbackBuffer& readback,
                            SDEngine::EditorLink::FrameCaptureService& service)
    {
        const std::filesystem::path path = std::filesystem::path(std::u8string(
            reinterpret_cast<const char8_t*>(service.GetPending().path.data()), service.GetPending().path.size()));
        if (const auto idle = frames.WaitIdle(); !idle)
        {
            service.Fail(std::format("GPU の完了を待てない: {}", DescribeHresult(idle.error())));
            return;
        }
        const auto pixels = readback.Read();
        if (!pixels)
        {
            service.Fail(std::format("描いた画像を読み戻せない: {}", DescribeHresult(pixels.error())));
            return;
        }
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        const auto saved = SDEngine::Asset::SaveImagePng(path, *pixels, readback.GetWidth(), readback.GetHeight());
        if (!saved)
        {
            service.Fail(std::format("PNG を書けない: {}", DescribeHresult(saved.error())));
            return;
        }
        SDEngine::LogInfo(std::format("[EditorLink] CaptureFrame: {} に {}x{} を書いた", path.string(),
                                      readback.GetWidth(), readback.GetHeight()));
        service.Complete(readback.GetWidth(), readback.GetHeight());
    }

    // F（FocusSelection）の対象の箱。選択（SetSelection）したエンティティの箱（FR-SV-03）。モデルが無いとき（ランタイムが
    // プロジェクトのフォルダを知らない）は、メッシュのエンティティも 1 m の立方体で扱う。
    std::optional<SDEngine::Bounds> FindMeshLocalBounds(SDEngine::ModelLibrary* models,
                                                        const SDEngine::AssetRef& reference)
    {
        if (models == nullptr)
        {
            return std::nullopt;
        }
        const auto mesh = models->FindMesh(reference);
        if (!mesh)
        {
            return std::nullopt;
        }
        const SDEngine::Asset::ModelData& model = models->GetModel(mesh->model);
        if (mesh->mesh >= model.meshes.size())
        {
            return std::nullopt;
        }
        return SDEngine::EditorLink::ComputeMeshLocalBounds(model.meshes[mesh->mesh]);
    }

    SDEngine::Bounds ComputeEditorSelectionBounds(SDEngine::Scene::SceneHolder& scene_holder,
                                                  SDEngine::ModelLibrary* models)
    {
        const SDEngine::EditorLink::MeshBoundsFunction mesh_bounds = [models](const SDEngine::AssetRef& reference) {
            return FindMeshLocalBounds(models, reference);
        };
        return SDEngine::EditorLink::ComputeSelectionBounds(scene_holder.Get(),
                                                            SDEngine::GetRenderExtractContext().selection, mesh_bounds);
    }

    // Scene View のカメラ（FR-SV-03）から、描画の Camera を作る。
    SDEngine::RenderPipeline::Camera MakeSceneViewCamera(const SDEngine::EditorLink::SceneCameraController& controller)
    {
        SDEngine::RenderPipeline::Camera camera;
        camera.position = controller.GetPosition();
        camera.rotation = controller.GetRotation();
        return camera;
    }
} // namespace SDEngine::App
