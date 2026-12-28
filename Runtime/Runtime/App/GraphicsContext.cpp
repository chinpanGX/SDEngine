#include "Runtime/App/GraphicsContext.h"

#include <format>

#include "Core/Log.h"
#include "RenderHardwareInterface/AgilitySdk.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "Runtime/App/AppCommon.h"
#include "Runtime/App/EditorConnection.h"
#include "Runtime/App/SceneSource.h"

namespace SDEngine::App
{
    namespace
    {
        constexpr uint32_t WINDOW_WIDTH = 1280;
        constexpr uint32_t WINDOW_HEIGHT = 720;
    } // namespace

    Result<std::unique_ptr<GraphicsContext>, int32_t> GraphicsContext::Create(const CommandLineOptions& options,
                                                                              SceneSource& scene,
                                                                              EditorConnection& connection,
                                                                              std::string_view window_title)
    {
        auto created = std::make_unique<GraphicsContext>();
        GraphicsContext& graphics = *created;

        // 窓、Device、SwapChain。
        connection.embedded = connection.editor != nullptr && !options.no_embed;
        auto created_window = Window::Create(window_title, WINDOW_WIDTH, WINDOW_HEIGHT, !connection.embedded);
        if (!created_window)
        {
            LogError(std::format("ウィンドウを作れない: {}", DescribeHresult(created_window.error())));
            return std::unexpected(1);
        }
        graphics.window = std::move(*created_window);

        ReportProgress(connection.editor.get(), "Device", 30);
        if (options.pix)
        {
            graphics.pix_capture.LoadCapturer();
        }
        graphics.enable_debug_layer = IS_DEBUG || options.debug_layer;
        auto created_device = RenderHardwareInterface::Device::Create(
            {.enable_debug_layer = graphics.enable_debug_layer, .enable_gpu_based_validation = options.gpu_validation});
        if (!created_device)
        {
            LogError(std::format("D3D12 のデバイスを作れない: {}", DescribeHresult(created_device.error())));
            return std::unexpected(1);
        }
        graphics.device = std::move(*created_device);

        const auto sdk = RenderHardwareInterface::GetLoadedAgilitySdkVersion();
        if (!sdk)
        {
            LogError(std::format("Agility SDK の版を読めない: {}", DescribeHresult(sdk.error())));
            return std::unexpected(1);
        }
        LogInfo(std::format("Agility SDK: {}.{}.{}.{}（SDK バージョン {}）: {}", sdk->major, sdk->minor, sdk->build,
                            sdk->revision, sdk->minor, sdk->path));
        LogInfo(std::format("Debug Layer: {}", graphics.enable_debug_layer ? "有効" : "無効"));
        graphics.agility_sdk = std::format("{}.{}.{}.{}", sdk->major, sdk->minor, sdk->build, sdk->revision);

        auto created_swap_chain = RenderHardwareInterface::SwapChain::Create(
            *graphics.device, graphics.window->GetHandle(), graphics.window->GetWidth(), graphics.window->GetHeight());
        if (!created_swap_chain)
        {
            LogError(std::format("スワップチェーンを作れない: {}", DescribeHresult(created_swap_chain.error())));
            return std::unexpected(1);
        }
        graphics.swap_chain = std::move(*created_swap_chain);

        // 描画の土台。
        auto created_frames = RenderHardwareInterface::FrameResources::Create(*graphics.device);
        if (!created_frames)
        {
            LogError(std::format("フレームのリソースを作れない: {}", DescribeHresult(created_frames.error())));
            return std::unexpected(1);
        }
        graphics.frames = std::move(*created_frames);

        graphics.barrier_mode = options.barrier_mode;
        graphics.async_compute = options.async_compute;
        graphics.surface_cache_trace = options.surface_cache_trace;
        if (graphics.barrier_mode == RenderHardwareInterface::BarrierMode::Enhanced &&
            !graphics.device->SupportsEnhancedBarriers())
        {
            LogWarning("この GPU は Enhanced Barriers を使えないので、従来のバリアを使う");
            graphics.barrier_mode = RenderHardwareInterface::BarrierMode::Legacy;
        }
        graphics.frames->GetCommandList().SetBarrierMode(graphics.barrier_mode);
        LogInfo(std::format("バリアの方式: {}", graphics.barrier_mode == RenderHardwareInterface::BarrierMode::Enhanced
                                                    ? "enhanced"
                                                    : "legacy"));

        auto created_timer = RenderGraph::GpuTimer::Create(*graphics.device, graphics.frames->GetFrameCount());
        if (!created_timer)
        {
            LogError(std::format("GPU のタイマを作れない: {}", DescribeHresult(created_timer.error())));
            return std::unexpected(1);
        }
        graphics.gpu_timer = std::move(*created_timer);

        const auto directory = ResolveShaderDirectory(options);
        if (!directory)
        {
            LogError(std::format("シェーダの場所を取得できない: {}", DescribeHresult(directory.error())));
            return std::unexpected(1);
        }
        ReportProgress(connection.editor.get(), "Shaders", 60);
        const std::filesystem::path path = *directory / "Triangle.hlsl";
        RenderHardwareInterface::ShaderCompiler compiler;
        const auto vertex = compiler.Compile(path, "VSMain", RenderHardwareInterface::ShaderStage::Vertex);
        const auto pixel = compiler.Compile(path, "PSMain", RenderHardwareInterface::ShaderStage::Pixel);
        if (!vertex || !pixel)
        {
            LogError(vertex ? pixel.error().message : vertex.error().message);
            return std::unexpected(1);
        }

        auto created_heap = RenderHardwareInterface::DescriptorHeap::Create(*graphics.device);
        if (!created_heap)
        {
            LogError(std::format("ディスクリプタヒープを作れない: {}", DescribeHresult(created_heap.error())));
            return std::unexpected(1);
        }
        graphics.heap = std::move(*created_heap);
        auto created_root = RenderHardwareInterface::RootSignature::Create(*graphics.device);
        if (!created_root)
        {
            LogError(std::format("ルートシグネチャを作れない: {}", DescribeHresult(created_root.error())));
            return std::unexpected(1);
        }
        graphics.root = std::move(*created_root);
        LogInfo(std::format("シェーダのフォルダ: {}", directory->string()));

        graphics.pipeline_cache.emplace(*graphics.device, *graphics.root);
        const RenderHardwareInterface::GraphicsPipelineDesc pipeline_desc{
            .vertex = {path.string(), "VSMain"},
            .pixel = {path.string(), "PSMain"},
            .format = graphics.swap_chain->GetCurrentBackBuffer().GetFormat()};
        const auto created_pipeline = graphics.pipeline_cache->GetOrCreate(pipeline_desc, *vertex, *pixel);
        if (!created_pipeline)
        {
            LogError(std::format("描画用の PSO を作れない: {}", DescribeHresult(created_pipeline.error())));
            return std::unexpected(1);
        }
        graphics.pipeline = *created_pipeline;

        // このログで、統合テストがホットリロードを確かめる。
        auto created_hot_reload = RenderPipeline::ShaderHotReload::Create(
            *graphics.pipeline_cache, *directory, {.on_replaced = [](RenderHardwareInterface::PipelineHandle) {
                LogInfo("[ShaderHotReload] シェーダを再コンパイルして PSO を差し替えた");
            }});
        if (!created_hot_reload)
        {
            LogError(std::format("シェーダの監視を始められない: {}", DescribeHresult(created_hot_reload.error())));
            return std::unexpected(1);
        }
        graphics.hot_reload = std::move(*created_hot_reload);

        graphics.asset_textures.emplace(*graphics.device, *graphics.heap, *graphics.frames);
        graphics.guid_textures.emplace(*graphics.asset_textures);
        if (scene.project_directory)
        {
            auto reloader = Asset::TextureReloader::Create(*scene.project_directory, scene.asset_registry);
            if (reloader)
            {
                graphics.texture_reloader = std::move(*reloader);
            }
            else
            {
                LogWarning(std::format("テクスチャの監視を始められない（ホットリロードしない）: {}",
                                       DescribeHresult(reloader.error())));
            }
        }
        return created;
    }
} // namespace SDEngine::App
