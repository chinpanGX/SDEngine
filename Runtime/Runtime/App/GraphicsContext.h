#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "Runtime/CommandLine.h"
#include "Core/Result.h"
#include "Asset/TextureReloader.h"
#include "Core/Window.h"
#include "RenderGraph/GpuTimer.h"
#include "RenderHardwareInterface/BarrierMode.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/PipelineCache.h"
#include "RenderHardwareInterface/PixCapture.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/SwapChain.h"
#include "RenderPipeline/GuidTextureTable.h"
#include "RenderPipeline/ShaderHotReload.h"
#include "RenderPipeline/TextureUploader.h"

namespace SDEngine::App
{
    struct EditorConnection;
    struct SceneSource;

    // 窓、Device、SwapChain と、その上に作る描画の土台。メンバーの宣言の順が、作る順で、壊す順の逆になる
    // （hot_reload と pipeline_cache は root と device より先、テクスチャの表は frames、heap、device より先に壊れる）。
    struct GraphicsContext
    {
        // 窓、Device、SwapChain、描画の土台を作る。失敗は終了コードで返す。
        static Result<std::unique_ptr<GraphicsContext>, int32_t> Create(const CommandLineOptions& options,
                                                                        SceneSource& scene,
                                                                        EditorConnection& connection,
                                                                        std::string_view window_title);

        std::unique_ptr<Window> window;
        RenderHardwareInterface::PixCapture pix_capture;
        bool enable_debug_layer = false;
        std::unique_ptr<RenderHardwareInterface::Device> device;
        std::string agility_sdk;
        std::unique_ptr<RenderHardwareInterface::SwapChain> swap_chain;
        std::unique_ptr<RenderHardwareInterface::FrameResources> frames;
        RenderHardwareInterface::BarrierMode barrier_mode = RenderHardwareInterface::BarrierMode::Enhanced;
        bool async_compute = false;
        RenderPipeline::SurfaceCacheTraceMode surface_cache_trace = RenderPipeline::SurfaceCacheTraceMode::RayQuery;
        std::unique_ptr<RenderGraph::GpuTimer> gpu_timer;
        std::unique_ptr<RenderHardwareInterface::DescriptorHeap> heap;
        std::unique_ptr<RenderHardwareInterface::RootSignature> root;
        std::optional<RenderHardwareInterface::PipelineCache> pipeline_cache;
        RenderHardwareInterface::PipelineHandle pipeline;
        std::unique_ptr<RenderPipeline::ShaderHotReload> hot_reload;
        std::optional<RenderPipeline::TextureUploader> asset_textures;
        std::optional<RenderPipeline::GuidTextureTable> guid_textures;
        std::unique_ptr<Asset::TextureReloader> texture_reloader;
    };
} // namespace SDEngine::App
