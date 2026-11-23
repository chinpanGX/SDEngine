#include "pch.h"

#include "RenderPipeline/GBuffer.h"

namespace SDEngine::RenderPipeline
{
    GBufferTargets CreateGBufferTargets(RenderGraph::RenderGraphBuilder& builder, uint32_t width, uint32_t height,
                                        RenderGraph::TextureHandle depth)
    {
        constexpr std::array<float, 4> CLEAR = {0.0f, 0.0f, 0.0f, 0.0f};
        const auto create = [&](std::string_view name, RenderHardwareInterface::Format format) {
            return builder.Create(name, {.width = width, .height = height, .format = format, .clear_color = CLEAR});
        };
        GBufferTargets targets;
        targets.gbuffer[0] = create("GBuffer0", GBUFFER0_FORMAT);
        targets.gbuffer[1] = create("GBuffer1", GBUFFER1_FORMAT);
        targets.gbuffer[2] = create("GBuffer2", GBUFFER2_FORMAT);
        targets.gbuffer[3] = create("GBuffer3", GBUFFER3_FORMAT);
        targets.motion_vectors = create("Motion Vectors", MOTION_VECTORS_FORMAT);
        targets.depth = depth;
        return targets;
    }
}
