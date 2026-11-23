#pragma once

#include <optional>

#include "Runtime/CommandLine.h"
#include "Core/Math.h"
#include "Core/Result.h"
#include "EditorLink/ChildWindowSurface.h"
#include "EditorLink/FrameCaptureService.h"
#include "EditorLink/GizmoController.h"
#include "EditorLink/NodeTreeService.h"
#include "EditorLink/Picking.h"
#include "EditorLink/ViewHost.h"
#include "EditorLink/ViewCameraService.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderPipeline/Camera.h"
#include "Runtime/ModelLibrary.h"
#include "Scene/SceneHolder.h"

namespace SDEngine::App
{
    struct EditorConnection;
    struct GraphicsContext;
    struct SceneSource;

    // Scene View の入力と選択（クリック選択、ギズモ、カメラ、埋め込みの子ウィンドウ）。メンバーの宣言の順が、
    // 作る順で、壊す順の逆になる（view_host は view_surface より先、camera_service は両方より後に壊れる）。
    struct SceneViewTools
    {
        // エディタにつないでいないときは、何も作らない（全部が空のまま）。
        static Result<std::unique_ptr<SceneViewTools>, int32_t> Create(const CommandLineOptions& options,
                                                                       SceneSource& scene, EditorConnection& connection,
                                                                       GraphicsContext& graphics);

        // 埋め込みの子ウィンドウがあれば、その SwapChain。無ければ window_swap_chain。
        RenderHardwareInterface::SwapChain& ActiveSwapChain(RenderHardwareInterface::SwapChain& window_swap_chain)
        {
            return view_surface ? view_surface->GetActiveSwapChain() : window_swap_chain;
        }

        std::optional<EditorLink::Picking> picking;
        std::optional<EditorLink::NodeTreeService> node_tree_service;
        ModelLibrary* gizmo_models = nullptr;
        std::optional<EditorLink::GizmoController> gizmo;
        std::optional<EditorLink::ViewCameraService> camera_service;
        std::optional<EditorLink::ChildWindowSurface> view_surface;
        std::optional<EditorLink::ViewHost> view_host;
    };

    void WriteCapturedFrame(RenderHardwareInterface::FrameResources& frames,
                            const RenderHardwareInterface::ReadbackBuffer& readback,
                            EditorLink::FrameCaptureService& service);
    std::optional<Bounds> FindMeshLocalBounds(ModelLibrary* models, const AssetRef& reference);
    Bounds ComputeEditorSelectionBounds(Scene::SceneHolder& scene_holder, ModelLibrary* models);
    RenderPipeline::Camera MakeSceneViewCamera(const EditorLink::SceneCameraController& controller);
} // namespace SDEngine::App
