#pragma once

#include <optional>

#include "Runtime/CommandLine.h"
#include "Core/Math.h"
#include "Core/Result.h"
#include "EditorLink/AnimatorStateService.h"
#include "EditorLink/AudioMeterService.h"
#include "EditorLink/ParticlePreviewService.h"
#include "EditorLink/AudioPreviewService.h"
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
#include "RenderPipeline/RenderScene.h"
#include "Runtime/ModelLibrary.h"
#include "Scene/SceneHolder.h"
#include "Scene/UI/UiScreenSize.h"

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
        std::optional<EditorLink::AudioPreviewService> audio_preview;
        std::optional<EditorLink::AudioMeterService> audio_meters;
        std::optional<EditorLink::ParticlePreviewService> particle_preview;
        std::optional<EditorLink::AnimatorStateService> animator_state;
        ModelLibrary* gizmo_models = nullptr;
        std::optional<EditorLink::GizmoController> gizmo;
        std::optional<EditorLink::ViewCameraService> camera_service;
        std::optional<EditorLink::ChildWindowSurface> view_surface;
        std::optional<EditorLink::ViewHost> view_host;
        // Game View（view_id 1）の子ウィンドウ。入力は、Game View 用の InputQueue に入る。
        std::optional<EditorLink::ChildWindowSurface> game_surface;
        std::optional<EditorLink::ViewHost> game_host;
        // この フレームで Game View を描いたか（描いたときだけ Present する）。
        bool game_drawn = false;
        // UpdateScene がカメラを Scene View のものに替える前に退避した、ECS のカメラ（Game View が描く）。
        std::optional<RenderPipeline::RenderCamera> game_camera;
        // エディタに送り済みのメインカメラの名前。Game View の子ウィンドウが新しく繋がったときも送り直す。
        std::string sent_main_camera_name;
        Scene::UiScreenSize sent_ui_screen_size;
        bool game_state_sent = false;
    };

    void WriteCapturedFrame(RenderHardwareInterface::FrameResources& frames,
                            const RenderHardwareInterface::ReadbackBuffer& readback,
                            EditorLink::FrameCaptureService& service);
    std::optional<Bounds> FindMeshLocalBounds(ModelLibrary* models, const AssetRef& reference);
    Bounds ComputeEditorSelectionBounds(Scene::SceneHolder& scene_holder, ModelLibrary* models);
    RenderPipeline::Camera MakeSceneViewCamera(const EditorLink::SceneCameraController& controller);
    // 音の 2 つの受け口（試し聞きと、鳴っている大きさ）と、Animator の状態の受け口へ渡す。
    // まだ作っていない受け口には渡さない。
    void HandleServiceMessage(SceneViewTools& view_tools, const EditorLink::Envelope& envelope);
    // 試し再生の受け口へ渡す。まだ作っていなければ渡さない。
    void HandleParticlePreviewMessage(SceneViewTools& view_tools, const EditorLink::Envelope& envelope);
    // 毎フレーム、システムを回す前に呼ぶ。再生を始めたフレームに、試し再生の粒を残さないため。
    // fixed_delta_seconds があれば、実時間の経過時間の代わりに使う（撮影のとき）。
    void UpdateParticlePreview(SceneViewTools& view_tools, Scene::Scene& scene, std::span<const Guid> selection,
                               bool is_stopped, std::optional<float> fixed_delta_seconds);
    // フレームの終わり（システムを更新し、音を進めたあと）に、毎回呼ぶ。
    void UpdateServices(SceneViewTools& view_tools, EditorLink::AudioMeterService::Clock::time_point now);
} // namespace SDEngine::App
