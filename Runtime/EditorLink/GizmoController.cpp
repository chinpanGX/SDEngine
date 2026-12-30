#include "pch.h"

#include "EditorLink/GizmoController.h"

#include <algorithm>
#include <cmath>

#include <imgui.h>

#include <ImGuizmo.h>

#include "EditorLink/GizmoHitTest.h"
#include "EditorLink/UiHandles.h"
#include "Scene/Entity.h"
#include "Scene/UI/UiLayoutResult.h"
#include "Scene/Scene.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        constexpr size_t RESERVED_TARGETS = 64;
    }

    float GizmoController::ComputeScreenFactor(const RenderPipeline::Camera& camera, uint32_t width, uint32_t height,
                                               const Float3& position)
    {
        return ComputeGizmoScreenFactor(camera, width, height, position);
    }

    GizmoController::GizmoController(SendFunction send_, SceneFunction scene_, MeshBoundsFunction mesh_bounds_)
        : send(std::move(send_)), get_scene(std::move(scene_)), mesh_bounds(std::move(mesh_bounds_))
    {
        this->input.pending_input.reserve(256);
        this->target_set.targets.reserve(RESERVED_TARGETS);
        this->target_set.center_cache_worlds.reserve(RESERVED_TARGETS);
        this->selection.reserve(RESERVED_TARGETS);
    }

    GizmoController::~GizmoController() = default;

    void GizmoController::SetSnap(const SnapSettings& new_snap)
    {
        const SnapSettings defaults;
        const auto valid = [](float step, float fallback) {
            return std::isfinite(step) && step > 0.0f ? step : fallback;
        };
        this->snap = {.move = valid(new_snap.move, defaults.move),
                      .rotate = valid(new_snap.rotate, defaults.rotate),
                      .scale = valid(new_snap.scale, defaults.scale)};
    }

    void GizmoController::SetTool(GizmoTool new_tool, GizmoPivot new_pivot, GizmoSpace new_space)
    {
        if (new_tool == this->tool && new_pivot == this->pivot && new_space == this->space)
        {
            return;
        }
        this->tool = new_tool;
        this->pivot = new_pivot;
        this->space = new_space;
        this->selection_dirty = true;
        // ドラッグの途中で変わったら、取りやめる（次のフレームで開始の値に戻す）。
        this->RequestCancel();
    }

    void GizmoController::SetSelection(std::span<const Guid> new_selection, const std::optional<Guid>& new_primary)
    {
        const bool same = std::ranges::equal(this->selection, new_selection) && this->primary == new_primary;
        if (same)
        {
            return;
        }
        this->selection.assign(new_selection.begin(), new_selection.end());
        this->primary = new_primary;
        this->selection_dirty = true;
        this->RequestCancel();
    }

    void GizmoController::RequestCancel()
    {
        // 内側を押しただけなら、まだ何も送っていないので、その場でやめる。
        // 次の MouseMove まで待つと、ツールや選択を戻したときに、前の押しでドラッグが始まるため。
        if (this->ui_drag.phase == UiHandleDrag::Phase::Pressed)
        {
            this->ui_drag.phase = UiHandleDrag::Phase::Idle;
        }
        if (this->IsDragging())
        {
            this->input.cancel_requested = true;
        }
    }

    bool GizmoController::HandleMessage(const Envelope& envelope, const RenderPipeline::Camera& camera, uint32_t width,
                                        uint32_t height)
    {
        if (envelope.type == EditorLink::SetTool::TYPE_NAME)
        {
            if (const auto message = ReadMessage<EditorLink::SetTool>(envelope))
            {
                this->SetTool(message->tool, message->pivot, message->space);
            }
            return true;
        }
        if (envelope.type == EditorLink::SetViewOptions::TYPE_NAME)
        {
            // カメラの速度などは ViewCameraService が受ける。ここは刻みだけを使う。
            if (const auto message = ReadMessage<EditorLink::SetViewOptions>(envelope);
                message && message->view_id == SCENE_VIEW_ID)
            {
                this->SetSnap(
                    {.move = message->snap.move, .rotate = message->snap.rotate, .scale = message->snap.scale});
            }
            return true;
        }
        if (envelope.type == EditorLink::SetSelection::TYPE_NAME)
        {
            if (const auto message = ReadMessage<EditorLink::SetSelection>(envelope))
            {
                std::vector<Guid> guids;
                guids.reserve(message->ids.size());
                for (const std::string& id : message->ids)
                {
                    if (const auto guid = Guid::Parse(id))
                    {
                        guids.push_back(*guid);
                    }
                }
                this->SetSelection(guids, Guid::Parse(message->primary));
            }
            return true;
        }
        if (envelope.type == QueryGizmo::TYPE_NAME)
        {
            const GizmoScreenPoints points = this->GetScreenPoints(camera, width, height);
            QueryGizmoResult result;
            result.visible = points.visible;
            result.center = {points.center.x, points.center.y};
            result.x_axis = {points.axes[0].x, points.axes[0].y};
            result.y_axis = {points.axes[1].x, points.axes[1].y};
            result.z_axis = {points.axes[2].x, points.axes[2].y};
            Envelope response = MakeEnvelope(result);
            response.corr = envelope.corr;
            response.ok = true;
            this->SendEnvelope(response);
            return true;
        }
        return false;
    }

    void GizmoController::HandleInput(const InputEvent& event)
    {
        this->input.HandleInput(event);
    }

    void GizmoController::BeforeFrame(uint32_t, uint32_t)
    {
        this->input.BeforeFrame(this->IsDragging(), this->ctrl_down);
    }

    void GizmoController::Draw(const RenderPipeline::RenderScene& scene, uint32_t width, uint32_t height)
    {
        if (!scene.camera)
        {
            return;
        }
        this->DrawGizmo(scene.camera->camera, width, height);
    }

    bool GizmoController::UsesLocalAxes() const noexcept
    {
        // 拡大縮小は、ImGuizmo が常に Local で動く（Global だと、斜めの行列が歪むため）。
        return this->space == GizmoSpace::Local || this->tool == GizmoTool::Scale;
    }

    Matrix4x4 GizmoController::ComputeGizmoMatrix(Scene::Scene& scene)
    {
        return this->target_set.ComputeGizmoMatrix(scene, this->selection, this->primary, this->pivot,
                                                   this->UsesLocalAxes(), this->selection_dirty, this->mesh_bounds);
    }

    GizmoController::GizmoMode GizmoController::SelectMode(Scene::Scene& scene) const
    {
        if (this->tool == GizmoTool::Hand)
        {
            return GizmoMode::Hidden;
        }
        bool has_ui = false;
        bool has_root_canvas = false;
        for (const Guid& guid : this->selection)
        {
            const auto entity = scene.FindEntity(guid);
            // 根の World Space の Canvas は、Transform で動くので、3D の物として数える。
            if (entity && entity->Has<Scene::UiLayoutResult>() && !GizmoTargets::IsWorldRootCanvas(*entity))
            {
                has_ui = true;
                // 根の Canvas の配置は、画面の大きさから決まる。Transform を変えても動かない。
                has_root_canvas = has_root_canvas || entity->Read<Scene::UiLayoutResult>().canvas == guid;
            }
        }
        if (!has_ui)
        {
            return GizmoMode::Transform;
        }
        if (this->selection.size() >= 2 || has_root_canvas)
        {
            return GizmoMode::Hidden;
        }
        return this->tool == GizmoTool::Move ? GizmoMode::UiHandles : GizmoMode::Transform;
    }

    void GizmoController::DrawGizmo(const RenderPipeline::Camera& camera, uint32_t width, uint32_t height)
    {
        if (width == 0 || height == 0)
        {
            return;
        }
        Scene::Scene& scene = this->get_scene();
        const bool cancel = this->input.cancel_requested;
        this->input.cancel_requested = false;
        const GizmoMode gizmo_mode = this->SelectMode(scene);
        // UI のつまみの取りやめでは、ImGuizmo の操作は始まっていないので、下の印（force_release など）は立てない。
        this->ui_drag.Update(scene, camera, width, height, cancel, this->drag.session, this->space, this->send);
        DrawUiOverlay(*ImGui::GetBackgroundDrawList(), scene, this->selection,
                      gizmo_mode == GizmoMode::UiHandles ? std::optional<Guid>(this->selection.front()) : std::nullopt,
                      camera, width, height);
        // ドラッグ中は、対象を集め直さない（今までと同じに、ツールだけを見る）。
        bool visible = this->drag.dragging ? this->tool != GizmoTool::Hand : gizmo_mode == GizmoMode::Transform;
        if (this->drag.dragging && (cancel || !visible))
        {
            this->drag.CancelDrag(scene, this->target_set.targets, this->send);
            // マウスのボタンを離した扱いにして、ImGuizmo
            // の操作を終える。実際のボタンを離すまでは、新しい操作を始めない。
            this->input.force_release = true;
            this->input.ignore_using = true;
            this->input.reset_imguizmo = true;
            visible = false;
        }
        else if (!this->drag.dragging)
        {
            visible = visible && this->target_set.CollectTargets(scene, this->selection);
        }

        ImGuizmo::BeginFrame();
        ImGuizmo::SetOrthographic(false);
        ImGuizmo::SetRect(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height));
        ImGuizmo::AllowAxisFlip(false);
        if (this->input.reset_imguizmo)
        {
            // 操作の種類を変えたあとは、前の操作を終える処理が走らない。使用中の印を、ここで消す。
            this->input.reset_imguizmo = false;
            ImGuizmo::Enable(false);
            ImGuizmo::Enable(true);
        }
        if (!visible)
        {
            return;
        }

        const ImGuizmo::OPERATION operation = this->tool == GizmoTool::Rotate  ? ImGuizmo::ROTATE
                                              : this->tool == GizmoTool::Scale ? ImGuizmo::SCALE
                                                                               : ImGuizmo::TRANSLATE;
        const ImGuizmo::MODE mode = this->space == GizmoSpace::Local ? ImGuizmo::LOCAL : ImGuizmo::WORLD;
        const Matrix4x4 gizmo_input = this->drag.dragging ? this->drag.gizmo_current : this->ComputeGizmoMatrix(scene);
        Matrix4x4 matrix = gizmo_input;
        const float aspect = static_cast<float>(width) / static_cast<float>(height);
        const Matrix4x4 view = camera.GetViewMatrix();
        const Matrix4x4 projection = camera.GetProjectionMatrix(aspect);
        // グリッドスナップ: Ctrl を押しているあいだだけ、今のツールの刻みを渡す（スナップは ImGuizmo
        // の機能）。
        float snap_values[3] = {this->snap.move, this->snap.move, this->snap.move};
        if (this->tool == GizmoTool::Rotate)
        {
            snap_values[0] = snap_values[1] = snap_values[2] = this->snap.rotate;
        }
        else if (this->tool == GizmoTool::Scale)
        {
            snap_values[0] = snap_values[1] = snap_values[2] = this->snap.scale;
        }
        ImGuizmo::Manipulate(&view.m[0][0], &projection.m[0][0], operation, mode, &matrix.m[0][0], nullptr,
                             this->ctrl_down ? snap_values : nullptr);

        const bool using_now = ImGuizmo::IsUsing();
        if (this->input.ignore_using)
        {
            // 取りやめたドラッグが、ImGuizmo の側で終わるのを待つ。
            this->input.ignore_using = using_now;
            return;
        }
        if (!this->drag.dragging && using_now)
        {
            this->drag.BeginDrag(scene, this->target_set.targets, gizmo_input, this->tool, this->space, this->send);
        }
        if (this->drag.dragging)
        {
            this->drag.gizmo_current = matrix;
            this->drag.ApplyDrag(scene, this->target_set.targets, this->tool);
            this->drag.SendState(this->target_set.targets, !using_now, this->send);
            if (!using_now)
            {
                this->drag.dragging = false;
                this->target_set.targets.clear();
            }
        }
    }

    void GizmoController::SendEnvelope(const Envelope& envelope) const
    {
        if (this->send)
        {
            this->send(envelope);
        }
    }

    bool GizmoController::PrepareGizmo(Matrix4x4& gizmo)
    {
        if (this->tool == GizmoTool::Hand)
        {
            return false;
        }
        if (this->drag.dragging)
        {
            gizmo = this->drag.gizmo_current;
            return true;
        }
        Scene::Scene& scene = this->get_scene();
        if (this->SelectMode(scene) != GizmoMode::Transform || !this->target_set.CollectTargets(scene, this->selection))
        {
            return false;
        }
        gizmo = this->ComputeGizmoMatrix(scene);
        return true;
    }

    GizmoScreenPoints GizmoController::GetScreenPoints(const RenderPipeline::Camera& camera, uint32_t width,
                                                       uint32_t height)
    {
        Matrix4x4 gizmo;
        if (width == 0 || height == 0 || !this->PrepareGizmo(gizmo))
        {
            return {};
        }
        return ComputeGizmoScreenPoints(gizmo, this->UsesLocalAxes(), camera, width, height);
    }

    bool GizmoController::IsOverHandle(const RenderPipeline::Camera& camera, uint32_t width, uint32_t height, float x,
                                       float y)
    {
        Matrix4x4 gizmo;
        if (width == 0 || height == 0 || !this->PrepareGizmo(gizmo))
        {
            return false;
        }
        return IsOverGizmoHandle(gizmo, this->tool, this->UsesLocalAxes(), camera, width, height, x, y);
    }

    bool GizmoController::ConsumesForPicking(const InputEvent& event, const RenderPipeline::Camera& camera,
                                             uint32_t width, uint32_t height)
    {
        {
            // カメラと大きさを受け取るのは、この関数だけなので、UI のつまみの入力もここで見る。
            Scene::Scene& scene = this->get_scene();
            const std::optional<Guid> handle_target = this->SelectMode(scene) == GizmoMode::UiHandles
                                                          ? std::optional<Guid>(this->selection.front())
                                                          : std::nullopt;
            if (this->ui_drag.HandleInput(scene, handle_target, event, camera, width, height))
            {
                return true;
            }
        }
        if (event.type == InputEventType::Reset)
        {
            this->input.press_on_gizmo = false;
            return false;
        }
        if (event.button != MouseButton::Left)
        {
            return false;
        }
        if (event.type == InputEventType::MouseDown)
        {
            // Alt を押した左ボタンは、カメラの回転。
            this->input.press_on_gizmo = !event.alt && this->IsOverHandle(camera, width, height, event.x, event.y);
            return this->input.press_on_gizmo;
        }
        if (event.type == InputEventType::MouseUp)
        {
            const bool consumed = this->input.press_on_gizmo;
            this->input.press_on_gizmo = false;
            return consumed;
        }
        return false;
    }
}
