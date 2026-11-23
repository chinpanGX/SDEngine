#include "Runtime/App/RuntimeApp.h"

#include <format>

#include "Core/Log.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "Runtime/App/AppCommon.h"

namespace SDEngine::App
{
    std::optional<int32_t> RuntimeApp::CreateGraphics()
    {
        auto created_frames = RenderHardwareInterface::FrameResources::Create(*device);
        if (!created_frames)
        {
            LogError(std::format("フレームのリソースを作れない: {}", DescribeHresult(created_frames.error())));
            return 1;
        }
        frames = std::move(*created_frames);

        barrier_mode = options.barrier_mode;
        if (barrier_mode == RenderHardwareInterface::BarrierMode::Enhanced && !device->SupportsEnhancedBarriers())
        {
            LogWarning("この GPU は Enhanced Barriers を使えないので、従来のバリアを使う");
            barrier_mode = RenderHardwareInterface::BarrierMode::Legacy;
        }
        frames->GetCommandList().SetBarrierMode(barrier_mode);
        LogInfo(std::format("バリアの方式: {}",
                            barrier_mode == RenderHardwareInterface::BarrierMode::Enhanced ? "enhanced" : "legacy"));

        auto created_timer = RenderGraph::GpuTimer::Create(*device, frames->GetFrameCount());
        if (!created_timer)
        {
            LogError(std::format("GPU のタイマを作れない: {}", DescribeHresult(created_timer.error())));
            return 1;
        }
        gpu_timer = std::move(*created_timer);

        const auto directory = ResolveShaderDirectory(options);
        if (!directory)
        {
            LogError(std::format("シェーダの場所を取得できない: {}", DescribeHresult(directory.error())));
            return 1;
        }
        ReportProgress(editor.get(), "Shaders", 60);
        const std::filesystem::path path = *directory / "Triangle.hlsl";
        RenderHardwareInterface::ShaderCompiler compiler;
        const auto vertex = compiler.Compile(path, "VSMain", RenderHardwareInterface::ShaderStage::Vertex);
        const auto pixel = compiler.Compile(path, "PSMain", RenderHardwareInterface::ShaderStage::Pixel);
        if (!vertex || !pixel)
        {
            LogError(vertex ? pixel.error().message : vertex.error().message);
            return 1;
        }

        auto created_heap = RenderHardwareInterface::DescriptorHeap::Create(*device);
        if (!created_heap)
        {
            LogError(std::format("ディスクリプタヒープを作れない: {}", DescribeHresult(created_heap.error())));
            return 1;
        }
        heap = std::move(*created_heap);
        auto created_root = RenderHardwareInterface::RootSignature::Create(*device);
        if (!created_root)
        {
            LogError(std::format("ルートシグネチャを作れない: {}", DescribeHresult(created_root.error())));
            return 1;
        }
        root = std::move(*created_root);
        LogInfo(std::format("シェーダのフォルダ: {}", directory->string()));

        pipeline_cache.emplace(*device, *root);
        const RenderHardwareInterface::GraphicsPipelineDesc pipeline_desc{
            .vertex = {path.string(), "VSMain"},
            .pixel = {path.string(), "PSMain"},
            .format = swap_chain->GetCurrentBackBuffer().GetFormat()};
        const auto created_pipeline = pipeline_cache->GetOrCreate(pipeline_desc, *vertex, *pixel);
        if (!created_pipeline)
        {
            LogError(std::format("描画用の PSO を作れない: {}", DescribeHresult(created_pipeline.error())));
            return 1;
        }
        pipeline = *created_pipeline;

        // このログで、統合テストがホットリロードを確かめる（FR-PRJ-03）。
        auto created_hot_reload = RenderPipeline::ShaderHotReload::Create(
            *pipeline_cache, *directory, {.on_replaced = [](RenderHardwareInterface::PipelineHandle) {
                LogInfo("[ShaderHotReload] シェーダを再コンパイルして PSO を差し替えた");
            }});
        if (!created_hot_reload)
        {
            LogError(std::format("シェーダの監視を始められない: {}", DescribeHresult(created_hot_reload.error())));
            return 1;
        }
        hot_reload = std::move(*created_hot_reload);

        asset_textures.emplace(*device, *heap, *frames);
        guid_textures.emplace(*asset_textures);
        if (project_directory)
        {
            auto reloader = Asset::TextureReloader::Create(*project_directory, asset_registry);
            if (reloader)
            {
                texture_reloader = std::move(*reloader);
            }
            else
            {
                LogWarning(std::format("テクスチャの監視を始められない（ホットリロードしない）: {}",
                                       DescribeHresult(reloader.error())));
            }
        }
        return std::nullopt;
    }
} // namespace SDEngine::App
