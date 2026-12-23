#pragma once

#include "Core/Result.h"
#include "Runtime/TestScenes.h"
#include "Runtime/TestScenes/TestSceneCommon.h"

// RHI だけで描く基本のテストシーン（三角形、テクスチャの板、Render Graph の 3 パス）。

namespace SDEngine::TestScenes
{
    Result<TestSceneImage> RenderTriangle(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderTriangleOff(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderTriangleAdjust(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderTexturedQuad(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderTexturedQuadOff(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderTexturedQuadAdjust(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderRenderGraph(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderRenderGraphOff(Rhi::Device& device, const TestSceneRequest& request);
} // namespace SDEngine::TestScenes
