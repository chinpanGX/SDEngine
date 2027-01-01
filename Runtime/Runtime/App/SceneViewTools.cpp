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
#include "EditorLink/UiPicking.h"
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
#include "Runtime/App/FrameContent.h"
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
#include "Runtime/App/SceneSource.h"
#include "Runtime/App/GraphicsContext.h"
#include "Runtime/App/EditorConnection.h"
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

    // F（FocusSelection）の対象の箱。選択（SetSelection）したエンティティの箱。モデルが無いとき（ランタイムが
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

    // Scene View のカメラから、描画の Camera を作る。
    SDEngine::RenderPipeline::Camera MakeSceneViewCamera(const SDEngine::EditorLink::SceneCameraController& controller)
    {
        SDEngine::RenderPipeline::Camera camera;
        camera.position = controller.GetPosition();
        camera.rotation = controller.GetRotation();
        return camera;
    }

    Result<std::unique_ptr<SceneViewTools>, int32_t> SceneViewTools::Create(const CommandLineOptions& options,
                                                                            SceneSource& scene,
                                                                            EditorConnection& connection,
                                                                            GraphicsContext& graphics)
    {
        auto created = std::make_unique<SceneViewTools>();
        SceneViewTools& view_tools = *created;
        if (!connection.editor)
        {
            return created;
        }
        // Scene は読み戻しのあいだに入れ替わることがあるので、頼んだときの ID と違えば引かない。
        view_tools.picking.emplace(
            MakeSendFn(connection),
            [&scene](uint64_t scene_id, uint32_t entity_index) -> std::optional<Guid> {
                if (scene.scene_holder.Get().GetId() != scene_id)
                {
                    return std::nullopt;
                }
                const auto entity = scene.scene_holder.Get().FindEntityByPickId(entity_index);
                return entity ? std::optional<Guid>(entity->GetGuid()) : std::nullopt;
            },
            [&scene, &view_tools, &graphics](int32_t x, int32_t y) -> std::optional<Guid> {
                if (!view_tools.camera_service)
                {
                    return std::nullopt;
                }
                // UI を描くのは、Shaded でデバッグ表示が無いときだけ。見えていない UI は選ばない。
                // 描画に渡す値と同じ設定を読む。
                const auto& settings = view_tools.camera_service->GetDebugViewSettings();
                if (!IsSceneUiShown(settings.GetDrawMode(EditorLink::SCENE_VIEW_ID),
                                    settings.GetDebugViewMode(EditorLink::SCENE_VIEW_ID)))
                {
                    return std::nullopt;
                }
                const auto& back_buffer = view_tools.ActiveSwapChain(*graphics.swap_chain).GetCurrentBackBuffer();
                return EditorLink::PickUi(
                    scene.scene_holder.Get(), MakeSceneViewCamera(view_tools.camera_service->GetCamera()),
                    back_buffer.GetWidth(), back_buffer.GetHeight(), static_cast<float>(x), static_cast<float>(y));
            });
        if (scene.project_directory)
        {
            view_tools.node_tree_service.emplace(MakeSendFn(connection), scene.asset_registry,
                                                 *scene.project_directory);
        }
        view_tools.audio_preview.emplace(MakeSendFn(connection), scene.system_runner->GetAudioOutput());
        view_tools.audio_meters.emplace(MakeSendFn(connection), scene.system_runner->GetAudioOutput());
        view_tools.particle_preview.emplace(MakeSendFn(connection));
        view_tools.animator_state.emplace(MakeSendFn(connection), scene.scene_holder, scene.play_controller);
        view_tools.gizmo.emplace(
            MakeSendFn(connection), [&scene]() -> Scene::Scene& { return scene.scene_holder.Get(); },
            [&view_tools](const auto& ref) { return FindMeshLocalBounds(view_tools.gizmo_models, ref); });
        // 選択の外形は、シーンの描画用のもの（gizmo_models）ができていれば、そこから引く。
        view_tools.camera_service.emplace(EditorLink::ViewCameraServiceOptions{.test_mode = options.test_mode},
                                          MakeSendFn(connection), [&scene, &view_tools] {
                                              return ComputeEditorSelectionBounds(scene.scene_holder,
                                                                                  view_tools.gizmo_models);
                                          });
        if (connection.embedded)
        {
            view_tools.view_surface.emplace(*graphics.device, *graphics.swap_chain);
            view_tools.view_host.emplace(*view_tools.view_surface, MakeSendFn(connection));
            view_tools.view_host->SetInputQueue(&view_tools.camera_service->GetInputQueue());
            view_tools.game_surface.emplace(*graphics.device, *graphics.swap_chain);
            view_tools.game_host.emplace(*view_tools.game_surface, MakeSendFn(connection), EditorLink::GAME_VIEW_ID);
            view_tools.game_host->SetInputQueue(&view_tools.camera_service->GetGameInputQueue());
        }
        // ギズモが先に入力を見る。
        view_tools.camera_service->SetInputObserver([&view_tools, &graphics](const auto& event) {
            const auto& back_buffer = view_tools.ActiveSwapChain(*graphics.swap_chain).GetCurrentBackBuffer();
            const RenderPipeline::Camera camera = MakeSceneViewCamera(view_tools.camera_service->GetCamera());
            const bool consumed =
                view_tools.gizmo->ConsumesForPicking(event, camera, back_buffer.GetWidth(), back_buffer.GetHeight());
            view_tools.gizmo->HandleInput(event);
            if (!consumed)
            {
                view_tools.picking->HandleInput(event);
            }
        });
        return created;
    }

    void HandleServiceMessage(SceneViewTools& view_tools, const EditorLink::Envelope& envelope)
    {
        if (view_tools.audio_preview)
        {
            view_tools.audio_preview->HandleMessage(envelope);
        }
        if (view_tools.audio_meters)
        {
            view_tools.audio_meters->HandleMessage(envelope);
        }
        if (view_tools.animator_state)
        {
            view_tools.animator_state->HandleMessage(envelope);
        }
    }

    void HandleParticlePreviewMessage(SceneViewTools& view_tools, const EditorLink::Envelope& envelope)
    {
        if (view_tools.particle_preview)
        {
            view_tools.particle_preview->HandleMessage(envelope);
        }
    }

    void UpdateParticlePreview(SceneViewTools& view_tools, Scene::Scene& scene, std::span<const Guid> selection,
                               bool is_stopped, std::optional<float> fixed_delta_seconds)
    {
        if (view_tools.particle_preview)
        {
            view_tools.particle_preview->Update(scene, selection, is_stopped,
                                                EditorLink::ParticlePreviewService::Clock::now(), fixed_delta_seconds);
        }
    }

    void UpdateServices(SceneViewTools& view_tools, EditorLink::AudioMeterService::Clock::time_point now)
    {
        if (view_tools.audio_preview)
        {
            view_tools.audio_preview->Update();
        }
        if (view_tools.audio_meters)
        {
            view_tools.audio_meters->Update(now);
        }
        if (view_tools.animator_state)
        {
            view_tools.animator_state->Update(now);
        }
    }
} // namespace SDEngine::App
