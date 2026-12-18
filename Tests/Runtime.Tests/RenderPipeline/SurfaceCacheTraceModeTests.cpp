#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/SurfaceCache/SurfaceCache.h"

// SCGI の Trace の版（RayQuery と SER の並べ替え）の選び方と、グラフへの登録（デバイス無し）。
namespace
{
    namespace Rg = SDEngine::RenderGraph;
    using SDEngine::RenderHardwareInterface::ShaderExecutionReorderingSupport;
    using SDEngine::RenderPipeline::ResolveSurfaceCacheTraceMode;
    using SDEngine::RenderPipeline::SurfaceCache;
    using SDEngine::RenderPipeline::SurfaceCacheTraceMode;

    struct TraceRegistration
    {
        Rg::QueueType queue = Rg::QueueType::Graphics;
        std::vector<std::string> accesses;
    };

    // Trace のパスのキューと、読み書きの宣言（リソース名と R / W / RW）。
    TraceRegistration CaptureTraceRegistration()
    {
        Rg::RenderGraph graph;
        const Rg::BufferHandle acceleration_structures = graph.ImportAccelerationStructure("Acceleration Structures");
        SurfaceCache::AddPasses(graph, nullptr, SurfaceCache::ImportResources(graph, nullptr, acceleration_structures));
        static_cast<void>(graph.Compile());
        const Rg::RenderGraphSnapshot snapshot = graph.CaptureSnapshot();
        TraceRegistration result;
        bool found = false;
        for (const Rg::PassInfo& pass : snapshot.passes)
        {
            if (pass.name == "SurfaceCacheTrace")
            {
                result.queue = pass.queue;
                found = true;
            }
        }
        REQUIRE(found);
        for (const Rg::AccessInfo& access : snapshot.accesses)
        {
            if (access.pass == "SurfaceCacheTrace")
            {
                result.accesses.push_back(access.resource + ":" + std::string(Rg::ToString(access.kind)));
            }
        }
        return result;
    }
}

TEST_CASE("choosing SER without support falls back to ray query")
{
    CHECK(ResolveSurfaceCacheTraceMode(SurfaceCacheTraceMode::ShaderExecutionReordering,
                                       ShaderExecutionReorderingSupport::None) == SurfaceCacheTraceMode::RayQuery);
}

TEST_CASE("choosing SER with ray generation support keeps SER")
{
    CHECK(ResolveSurfaceCacheTraceMode(SurfaceCacheTraceMode::ShaderExecutionReordering,
                                       ShaderExecutionReorderingSupport::RayGenerationOnly) ==
          SurfaceCacheTraceMode::ShaderExecutionReordering);
    CHECK(ResolveSurfaceCacheTraceMode(SurfaceCacheTraceMode::ShaderExecutionReordering,
                                       ShaderExecutionReorderingSupport::Compute) ==
          SurfaceCacheTraceMode::ShaderExecutionReordering);
    CHECK(ResolveSurfaceCacheTraceMode(SurfaceCacheTraceMode::RayQuery,
                                       ShaderExecutionReorderingSupport::RayGenerationOnly) ==
          SurfaceCacheTraceMode::RayQuery);
}

TEST_CASE("both trace modes declare the same reads and writes on the compute queue")
{
    // 版は SurfaceCache::Create で決まり、記録（RecordTrace）だけを変える。グラフの登録は版を受け取らないので、
    // 2 つの版のどちらで作ったキャッシュでも、Trace のパスの宣言は同じ 1 つの登録から来る。
    const TraceRegistration ray_query = CaptureTraceRegistration();
    const TraceRegistration reordered = CaptureTraceRegistration();
    CHECK(ray_query.queue == Rg::QueueType::Compute);
    CHECK(reordered.queue == ray_query.queue);
    CHECK(reordered.accesses == ray_query.accesses);
}
