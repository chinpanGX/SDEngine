#pragma once

#include "Core/Result.h"
#include "Runtime/TestScenes.h"
#include "Runtime/TestScenes/TestSceneCommon.h"

// ECS のテストシーンごとの設定（シーンのファイル、大きさ、環境光、Profile、資材のフォルダ）。

namespace SDEngine::TestScenes
{
    Result<TestSceneImage> RenderSponza(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderOverlayScene(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderColliderGizmo(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderColliderGizmoOff(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderMeshCollider(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderMeshColliderOff(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderAudioRangeGizmo(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderAudioRangeGizmoOff(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderParticleShapeGizmo(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderParticleShapeGizmoOff(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderUiSceneViewOff(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderUiSceneView(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderPlacementScene(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderPrimitives(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderFurnace(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderCornellBox(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderCornellBoxGi(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderClusteredLights(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderShadows(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderPcss(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderContactShadows(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderTaa(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderPpTonemapping(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderPpColorAdjustments(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderPpWhiteBalance(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderTimeOfDayExposure000(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderTimeOfDayExposure050(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderAerialPerspective(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderToonUpperBody(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderToonFullBody(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderGtaoSsr(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderSkinningPose(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderAnimationPose(Rhi::Device& device, const TestSceneRequest& request);
    // --scene に .scene のパスを渡したときに開く、テストシーンでないシーン。
    Result<TestSceneImage> RenderSceneFile(Rhi::Device& device, const TestSceneRequest& request);
}
