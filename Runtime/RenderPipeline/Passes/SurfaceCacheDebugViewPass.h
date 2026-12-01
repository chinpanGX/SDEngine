#pragma once

#include <filesystem>
#include <memory>

#include "Core/Result.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderHardwareInterface/Format.h"

namespace SDEngine::RenderHardwareInterface
{
    class Device;
    class GraphicsPipelineState;
    class RootSignature;
    class ShaderCompiler;
}

namespace SDEngine::RenderPipeline
{
    struct DeferredPassData;
    struct PostProcessViewState;
    class SurfaceCache;
    enum class SurfaceCacheDebugView : uint32_t;
    struct SurfaceCacheDebugSettings;

    // GI パネルの Cell Index / Sample Count / Patch Age を、ポストプロセスのあとの出力に上書きする（FR-DBG-11）。
    class SurfaceCacheDebugViewPass
    {
      public:
        // shader_directory は Shaders/SurfaceCache（DebugView.hlsl と RayVisualization.hlsl がある所）。
        [[nodiscard]] static Result<std::unique_ptr<SurfaceCacheDebugViewPass>> Create(
            RenderHardwareInterface::Device& device, const RenderHardwareInterface::RootSignature& root,
            RenderHardwareInterface::ShaderCompiler& compiler, const std::filesystem::path& shader_directory,
            RenderHardwareInterface::Format output_format);
        ~SurfaceCacheDebugViewPass();
        SurfaceCacheDebugViewPass(const SurfaceCacheDebugViewPass&) = delete;
        SurfaceCacheDebugViewPass& operator=(const SurfaceCacheDebugViewPass&) = delete;

        // view が Off と GiOnly（ライティングで出す）のときは何も積まない。
        void AddPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle output, DeferredPassData& data,
                     PostProcessViewState& post, SurfaceCache& cache, SurfaceCacheDebugView view) const;

        // レイの可視化。選んだ画素の面が入るパッチが最後の Trace で撃ったレイを、線で出力に重ねる。
        // settings.ray_visualization が false のときは何も積まない。
        void AddRayPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle output, DeferredPassData& data,
                        PostProcessViewState& post, SurfaceCache& cache,
                        const SurfaceCacheDebugSettings& settings) const;

      private:
        SurfaceCacheDebugViewPass() = default;

        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> pipeline;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> ray_pipeline;
    };
}
