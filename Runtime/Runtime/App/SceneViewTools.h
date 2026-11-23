#pragma once

#include <optional>

#include "Core/Math.h"
#include "EditorLink/FrameCaptureService.h"
#include "EditorLink/ViewCameraService.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderPipeline/Camera.h"
#include "Runtime/ModelLibrary.h"
#include "Scene/SceneHolder.h"

namespace SDEngine::App
{
    void WriteCapturedFrame(RenderHardwareInterface::FrameResources& frames,
                            const RenderHardwareInterface::ReadbackBuffer& readback,
                            EditorLink::FrameCaptureService& service);
    std::optional<Bounds> FindMeshLocalBounds(ModelLibrary* models, const AssetRef& reference);
    Bounds ComputeEditorSelectionBounds(Scene::SceneHolder& scene_holder, ModelLibrary* models);
    RenderPipeline::Camera MakeSceneViewCamera(const EditorLink::SceneCameraController& controller);
} // namespace SDEngine::App
