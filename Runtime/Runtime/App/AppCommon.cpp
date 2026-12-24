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

namespace SDEngine::App
{
    std::string DescribeHresult(HRESULT hr)
    {
        return std::format("0x{:08X}", static_cast<uint32_t>(hr));
    }

    // 終わるときに、確保中の GPU メモリとプライベートバイト数をログに残す。
    void LogMemoryUsage(SDEngine::RenderHardwareInterface::Device& device)
    {
        const auto statistics = device.GetMemoryAllocator().GetStatistics();
        SDEngine::LogInfo(std::format("D3D12MA: 確保 {} バイト、{} 個。プライベートバイト数: {}",
                                      statistics.allocation_bytes, statistics.allocation_count,
                                      SDEngine::GetPrivateBytes()));
    }

    // 元のフォルダ Runtime/Shaders/ があればそれを、無ければ exe の隣の Shaders/ を読む。
    // 元のフォルダを読むので、ビルドし直さなくても書き換えたシェーダが反映される。
    SDEngine::Result<std::filesystem::path> ResolveShaderDirectory(const SDEngine::CommandLineOptions& options)
    {
        if (options.shader_dir)
        {
            return *options.shader_dir;
        }
#ifdef SDENGINE_SHADER_SOURCE_DIR
        const std::filesystem::path source_directory(SDENGINE_SHADER_SOURCE_DIR);
        std::error_code error;
        if (std::filesystem::is_directory(source_directory, error))
        {
            return source_directory;
        }
#endif
        return SDEngine::RenderHardwareInterface::GetShaderDirectory();
    }

    // バイト列をそのまま書く。テキストモードだと改行が CRLF になり、リポジトリのファイルと比べられない。
    bool WriteBinaryFile(const std::filesystem::path& path, const std::string& content)
    {
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        stream.write(content.data(), static_cast<std::streamsize>(content.size()));
        stream.flush();
        if (!stream)
        {
            SDEngine::LogError(std::format("ファイルを書けない: {}", path.string()));
            return false;
        }
        return true;
    }

    // エディタへ初期化の段階を知らせる。送れなくても、初期化は続ける（切断は、ループの中で扱う）。
    void ReportProgress(SDEngine::EditorLink::EditorSession* editor, std::string_view stage, int32_t percent)
    {
        if (editor != nullptr)
        {
            static_cast<void>(editor->SendInitProgress({.stage = std::string(stage), .percent = percent}));
        }
    }

    void LogExecutionOrder(const SDEngine::Scene::SystemRunner& runner)
    {
        constexpr std::array<std::string_view, SDEngine::FRAME_TIMING_COUNT> STAGE_NAMES = {
            "Initialization", "Simulation", "Presentation"};
        const auto order = runner.GetExecutionOrder();
        for (const auto& [stage, names] : std::views::enumerate(order))
        {
            std::string joined;
            for (const std::string& name : names)
            {
                joined += joined.empty() ? name : " -> " + name;
            }
            SDEngine::LogInfo(std::format("システムの順番 {}: {}", STAGE_NAMES[static_cast<uint32_t>(stage)],
                                          joined.empty() ? "(なし)" : joined));
        }
    }

    std::filesystem::path GetExecutableDirectory()
    {
        // 長いパスでは、バッファが足りないと途中で切れた値が返る。足りるまで広げて読み直す。
        std::wstring buffer(MAX_PATH, L'\0');
        for (;;)
        {
            const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
            if (length == 0)
            {
                return {};
            }
            if (length < buffer.size())
            {
                buffer.resize(length);
                return std::filesystem::path(buffer).parent_path();
            }
            buffer.resize(buffer.size() * 2);
        }
    }

    namespace
    {
        // リポジトリの根: exe の場所から上へたどって SDEngine.slnx のあるフォルダ。見つからなければ空。
        std::optional<std::filesystem::path> FindRepositoryDirectory()
        {
            std::error_code error;
            for (std::filesystem::path directory = GetExecutableDirectory(); !directory.empty();
                 directory = directory.parent_path())
            {
                if (std::filesystem::exists(directory / "SDEngine.slnx", error))
                {
                    return directory;
                }
                if (directory == directory.root_path())
                {
                    break;
                }
            }
            return std::nullopt;
        }
    } // namespace

    // プロジェクトの根: --project-dir、無ければリポジトリの根の下のデモのプロジェクト（Samples/Demo）。
    // リポジトリの根が見つからなければ空。Assets/ があるかは調べない。
    std::optional<std::filesystem::path> FindProjectDirectory(const SDEngine::CommandLineOptions& options)
    {
        if (options.project_dir)
        {
            return options.project_dir;
        }
        if (const auto repository = FindRepositoryDirectory())
        {
            return *repository / "Samples" / "Demo";
        }
        return std::nullopt;
    }

    // PIX のキャプチャ（.wpix）の書き先。--project-dir、無ければリポジトリの根の Build/Captures/。
    // デモのプロジェクトの下には書かない（キャプチャは、ビルドの出力と同じ場所に集める）。根が無ければ exe の隣の
    // Captures/。
    std::filesystem::path GetCapturesDirectory(const SDEngine::CommandLineOptions& options)
    {
        if (const auto root = options.project_dir ? options.project_dir : FindRepositoryDirectory())
        {
            return *root / "Build" / "Captures";
        }
        return GetExecutableDirectory() / "Captures";
    }
} // namespace SDEngine::App
