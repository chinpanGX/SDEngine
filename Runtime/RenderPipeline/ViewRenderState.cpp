#include "pch.h"

#include "RenderPipeline/ViewRenderState.h"

#include "RenderPipeline/PostProcess/PostProcessPass.h"

namespace SDEngine::RenderPipeline
{
    ViewRenderState::ViewRenderState() = default;
    ViewRenderState::ViewRenderState(std::unique_ptr<PostProcessViewState> post) : post_state(std::move(post))
    {
    }
    ViewRenderState::~ViewRenderState() = default;
    ViewRenderState::ViewRenderState(ViewRenderState&&) noexcept = default;
    ViewRenderState& ViewRenderState::operator=(ViewRenderState&&) noexcept = default;
}
