#include <doctest/doctest.h>

#include "RenderHardwareInterface/RaytracingSupport.h"

namespace Rhi = SDEngine::RenderHardwareInterface;

// SER は SM 6.9 と DXR Tier 1.2 がそろったときだけ使え、compute で並べ替えられるかで 2 つに分かれる。
TEST_CASE("shader execution reordering support follows the reported shader model and tier")
{
    using Rhi::DecideSerSupport;
    using Rhi::RaytracingTier;
    using Rhi::ShaderExecutionReorderingSupport;
    CHECK(DecideSerSupport({.highest_shader_model = 0x68, .raytracing_tier = RaytracingTier::Tier1_2}) ==
          ShaderExecutionReorderingSupport::None);
    CHECK(DecideSerSupport({.highest_shader_model = 0x69, .raytracing_tier = RaytracingTier::Tier1_1}) ==
          ShaderExecutionReorderingSupport::None);
    CHECK(DecideSerSupport({.highest_shader_model = 0x69, .raytracing_tier = RaytracingTier::Tier1_2}) ==
          ShaderExecutionReorderingSupport::RayGenerationOnly);
    CHECK(DecideSerSupport(
              {.highest_shader_model = 0x69, .raytracing_tier = RaytracingTier::Tier1_2, .reorder_in_compute = true}) ==
          ShaderExecutionReorderingSupport::Compute);
}
