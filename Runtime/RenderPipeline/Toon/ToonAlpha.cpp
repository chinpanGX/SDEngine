#include "pch.h"

#include "RenderPipeline/Toon/ToonAlpha.h"

namespace SDEngine::RenderPipeline
{
    ToonAlphaState ResolveToonAlphaState(const ToonAlphaInput& input) noexcept
    {
        ToonAlphaState state;
        state.queue_offset = input.render_queue_offset_number;
        switch (input.alpha_mode)
        {
        case Asset::AlphaMode::Blend:
            state.pass = ToonPass::Transparent;
            state.in_depth_prepass = false;
            state.blend = true;
            state.depth_write = input.transparent_with_z_write;
            break;
        case Asset::AlphaMode::Mask:
            state.alpha_test = true;
            break;
        case Asset::AlphaMode::Opaque:
            break;
        }
        return state;
    }
}
