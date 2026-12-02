#include <doctest/doctest.h>

#include "RenderPipeline/SurfaceCache/SurfaceCache.h"

// SCGI の Trace の版（RayQuery と SER の並べ替え）の選び方。
namespace
{
    using SDEngine::RenderHardwareInterface::ShaderExecutionReorderingSupport;
    using SDEngine::RenderPipeline::ResolveSurfaceCacheTraceMode;
    using SDEngine::RenderPipeline::SurfaceCacheTraceMode;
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
