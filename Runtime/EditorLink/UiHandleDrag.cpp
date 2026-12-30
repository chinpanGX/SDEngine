#include "pch.h"

#include "EditorLink/UiHandleDrag.h"

#include <cmath>

#include "EditorLink/Picking.h"
#include "EditorLink/UiHandles.h"
#include "EditorLink/UiPicking.h"
#include "RenderPipeline/Camera.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        [[nodiscard]] bool Same(const Scene::RectTransform& a, const Scene::RectTransform& b)
        {
            return a.anchor_min == b.anchor_min && a.anchor_max == b.anchor_max &&
                   a.anchored_position == b.anchored_position && a.size_delta == b.size_delta && a.pivot == b.pivot;
        }

        [[nodiscard]] GizmoRectState MakeState(const Guid& guid, const Scene::RectTransform& value)
        {
            return {.guid = guid.ToString(),
                    .anchor_min = value.anchor_min,
                    .anchor_max = value.anchor_max,
                    .anchored_position = value.anchored_position,
                    .size_delta = value.size_delta};
        }

        void Send(const GizmoDrag::SendFunction& send, const Envelope& envelope)
        {
            if (send)
            {
                send(envelope);
            }
        }

        void Write(Scene::Entity& entity, const Scene::RectTransform& value)
        {
            // 変わらないときは書かない（書くと、変更の印が付いて配置を計算し直すため）。
            if (!Same(entity.Read<Scene::RectTransform>(), value))
            {
                entity.Get<Scene::RectTransform>() = value;
            }
        }
    }

    void UiHandleDrag::TrackPointer(const InputEvent& event)
    {
        if (this->phase != Phase::Pressed && this->phase != Phase::Dragging)
        {
            return;
        }
        this->current = {event.x, event.y};
        // クリックの判定（Picking）と同じ比べ方にする。境目で、クリックにもドラッグにもならない入力を作らないため。
        if (this->phase == Phase::Pressed && (std::abs(event.x - this->press.x) > Picking::CLICK_TOLERANCE_PIXELS ||
                                              std::abs(event.y - this->press.y) > Picking::CLICK_TOLERANCE_PIXELS))
        {
            this->phase = Phase::Dragging;
        }
    }

    bool UiHandleDrag::HandleInput(Scene::Scene& scene, const std::optional<Guid>& new_target, const InputEvent& event,
                                   const RenderPipeline::Camera& camera, uint32_t width, uint32_t height)
    {
        switch (event.type)
        {
        case InputEventType::Reset:
            // Dragging は、次の Update が取りやめる（GizmoCancel を送るため）。
            if (this->phase == Phase::Pressed)
            {
                this->phase = Phase::Idle;
            }
            return false;
        case InputEventType::MouseMove:
            this->TrackPointer(event);
            return false;
        case InputEventType::MouseUp: {
            if (event.button != MouseButton::Left)
            {
                return false;
            }
            this->TrackPointer(event);
            bool consumed = this->swallow_release;
            if (this->phase == Phase::Dragging)
            {
                this->phase = Phase::Released;
                consumed = true;
            }
            else if (this->phase == Phase::Pressed)
            {
                this->phase = Phase::Idle;
            }
            this->swallow_release = false;
            return consumed;
        }
        case InputEventType::MouseDown:
            break;
        default:
            return false;
        }

        // Alt を押した左ボタンと、ほかのボタンは、カメラの操作。
        if (event.button != MouseButton::Left || event.alt)
        {
            return false;
        }
        this->swallow_release = false;
        if (this->phase == Phase::Released)
        {
            // 終了をまだ送っていない。この押しは、離すまでを捨てる（次のドラッグにも、クリックにもしない）。
            this->swallow_release = true;
            return true;
        }
        if (this->phase == Phase::Dragging)
        {
            return true;
        }
        this->phase = Phase::Idle;
        if (!new_target || width == 0 || height == 0)
        {
            return false;
        }
        const std::optional<UiHandleView> view = MakeUiHandleView(scene, *new_target);
        if (!view)
        {
            return false;
        }
        const UiHandle hit = HitTestUiHandles(*view, camera, width, height, event.x, event.y);
        // アンカーは親の中の割合なので、親の局所座標で測る。
        const Scene::UiLayoutResult* press_layout = hit >= UiHandle::AnchorMinMin ? view->parent : view->element;
        const std::optional<Float2> local =
            hit != UiHandle::None && press_layout != nullptr
                ? ScreenToUiLocal(*press_layout, view->canvas_to_world, camera, width, height, event.x, event.y)
                : std::nullopt;
        if (!local)
        {
            return false;
        }

        this->target = *new_target;
        this->handle = hit;
        this->press = {event.x, event.y};
        this->current = this->press;
        this->press_local = *local;
        this->start_canvas_to_world = view->canvas_to_world;
        this->start = UiDragStart{};
        this->start.value = *view->value;
        this->start.size = {view->element->rect.size.x, view->element->rect.size.y};
        if (view->parent != nullptr)
        {
            this->start.parent_size = {view->parent->rect.size.x, view->parent->rect.size.y};
        }
        const auto entity = scene.FindEntity(this->target);
        if (entity && entity->Has<Scene::Transform>())
        {
            const Scene::Transform& transform = entity->Read<Scene::Transform>();
            this->start.rotation = {transform.local_rotation.x, transform.local_rotation.y, transform.local_rotation.z,
                                    transform.local_rotation.w};
            this->start.scale = {transform.local_scale.x, transform.local_scale.y, transform.local_scale.z};
        }
        this->start_layout = *view->element;
        this->start_parent_layout.reset();
        if (view->parent != nullptr)
        {
            this->start_parent_layout = *view->parent;
        }
        this->last_sent = this->start.value;
        this->begun = false;
        if (hit == UiHandle::Inside)
        {
            // クリックの選択かもしれないので、Picking にも渡す。
            this->phase = Phase::Pressed;
            return false;
        }
        this->phase = Phase::Dragging;
        return true;
    }

    void UiHandleDrag::Update(Scene::Scene& scene, const RenderPipeline::Camera& camera, uint32_t width,
                              uint32_t height, bool cancel, int32_t& session, GizmoSpace space,
                              const GizmoDrag::SendFunction& send)
    {
        if (!this->IsDragging())
        {
            return;
        }
        auto entity = scene.FindEntity(this->target);
        const bool alive = entity && entity->Has<Scene::RectTransform>();
        if (cancel || !alive)
        {
            if (alive)
            {
                Write(*entity, this->start.value);
            }
            if (this->begun)
            {
                GizmoCancel message;
                message.session = session;
                Send(send, MakeEnvelope(message));
            }
            // ボタンは押したままなので、続く MouseUp をクリックの選択にしない。
            if (this->phase == Phase::Dragging)
            {
                this->swallow_release = true;
            }
            this->phase = Phase::Idle;
            this->begun = false;
            return;
        }

        if (!this->begun)
        {
            ++session;
            GizmoBegin begin;
            begin.session = session;
            begin.tool = GizmoTool::Move;
            begin.space = space;
            begin.rects.push_back(MakeState(this->target, this->start.value));
            Send(send, MakeEnvelope(begin));
            this->begun = true;
        }

        // 交点が無いとき（光線が面と平行、交点がカメラの後ろ）は、直前の値のままにする。
        Scene::RectTransform value = entity->Read<Scene::RectTransform>();
        // アンカーは親の中の割合なので、親の局所座標で測る。どちらも、開始の配置で測る（途中の結果に足さないため）。
        const bool is_anchor = this->handle >= UiHandle::AnchorMinMin;
        const Scene::UiLayoutResult* space_layout =
            is_anchor ? (this->start_parent_layout ? &*this->start_parent_layout : nullptr) : &this->start_layout;
        if (space_layout != nullptr)
        {
            const std::optional<Float2> to = ScreenToUiLocal(*space_layout, this->start_canvas_to_world, camera, width,
                                                             height, this->current.x, this->current.y);
            if (to)
            {
                // 押した時点の印を、終わりまで使う（ほかの値も、開始の配置から計算するため）。
                value = ApplyUiDrag(this->start, this->handle,
                                    Float2{to->x - this->press_local.x, to->y - this->press_local.y},
                                    this->start_layout.driven);
            }
        }
        Write(*entity, value);

        if (this->phase == Phase::Released)
        {
            GizmoEnd end;
            end.session = session;
            end.rects.push_back(MakeState(this->target, value));
            Send(send, MakeEnvelope(end));
            this->phase = Phase::Idle;
            this->begun = false;
            return;
        }
        if (!Same(value, this->last_sent))
        {
            GizmoUpdate update;
            update.session = session;
            update.rects.push_back(MakeState(this->target, value));
            Send(send, MakeEnvelope(update));
            this->last_sent = value;
        }
    }
}
