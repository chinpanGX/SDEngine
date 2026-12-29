#include "pch.h"
#include "Scene/UI/UiScrollSystem.h"

#include <cmath>
#include <optional>

#include "Scene/ComponentRegistration.h"
#include "Scene/Hierarchy.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/UI/ScrollMath.h"
#include "Scene/UI/ScrollRect.h"
#include "Scene/UI/ScrollRectState.h"
#include "Scene/UI/InputField.h"
#include "Scene/UI/Scrollbar.h"
#include "Scene/UI/Selectable.h"
#include "Scene/UI/Slider.h"
#include "Scene/UI/UiHitTest.h"
#include "Scene/UI/UiLayoutMath.h"
#include "Scene/UI/UiLayoutResult.h"
#include "Scene/UI/UiLayoutScroll.h"

namespace SDEngine::Scene
{
    namespace
    {
        // 押した位置からこれ以上動いたら、ドラッグにする。描画の解像度の px で、Canvas の倍率は掛けない。
        constexpr float DRAG_THRESHOLD_PIXELS = 10.0f;

        void EndPress(ScrollRectState& state)
        {
            state.is_pressed = false;
            state.is_dragging = false;
        }

        void EndAllPresses(Scene& scene)
        {
            scene.ForEach<ScrollRectState>([](Entity entity) { EndPress(entity.Get<ScrollRectState>()); });
        }

        // hit から親へたどり、最初に見つかる有効な Scroll Rect。yields_to_draggables が真なら、ドラッグを使う
        // 有効な部品（Slider、Scrollbar、Input Field）が先にあれば空。
        [[nodiscard]] std::optional<Entity> FindScrollRect(Scene& scene, const Guid& hit, bool yields_to_draggables)
        {
            std::optional<Entity> entity = scene.FindEntity(hit);
            while (entity)
            {
                // 操作できないものにも譲る（Unity と同じ）。
                if (yields_to_draggables && ((entity->Has<Slider>() && entity->Read<Slider>().enabled) ||
                                             (entity->Has<Scrollbar>() && entity->Read<Scrollbar>().enabled) ||
                                             (entity->Has<InputField>() && entity->Read<InputField>().enabled)))
                {
                    return std::nullopt;
                }
                if (entity->Has<ScrollRect>() && entity->Read<ScrollRect>().enabled)
                {
                    // 範囲が使えなくても、外側の Scroll Rect へは進まない。
                    return entity->Has<ScrollRectState>() && entity->Read<ScrollRectState>().has_bounds ? entity
                                                                                                        : std::nullopt;
                }
                entity = entity->Has<Parent>() ? scene.FindEntity(entity->Read<Parent>().parent) : std::nullopt;
            }
            return std::nullopt;
        }

        // 範囲も一緒に動かす。同じフレームのホイールとドラッグが、同じ範囲から計算できるようにするため。
        void MoveContent(ScrollRectState& state, int32_t axis, float delta)
        {
            const float offset = AxisOf(state.offset, axis) + delta;
            if (!std::isfinite(offset))
            {
                return;
            }
            AxisOf(state.offset, axis) = offset;
            AxisOf(state.content_bounds.min, axis) += delta;
        }

        void Scroll(const ScrollRect& scroll, ScrollRectState& state, float wheel_steps)
        {
            state.is_scrolling = true;
            if (!std::isfinite(scroll.scroll_sensitivity) || (!scroll.horizontal && !scroll.vertical))
            {
                return;
            }
            const int32_t axis = scroll.vertical ? 1 : 0;
            MoveContent(state, axis, -wheel_steps * scroll.scroll_sensitivity);
            if (scroll.movement_type == ScrollMovementType::Clamped)
            {
                MoveContent(state, axis, FindScrollOverflow(scroll, state.content_bounds, state.view_rect, axis));
            }
        }

        // マウスの位置を、枠の局所座標にする。
        [[nodiscard]] std::optional<Vector2> FindCursor(Scene& scene, const ScrollRectState& state,
                                                        Vector2 screen_position)
        {
            const std::optional<Entity> view = scene.FindEntity(state.view_entity);
            if (!view || !view->Has<UiLayoutResult>())
            {
                return std::nullopt;
            }
            return ScreenToLocal(view->Read<UiLayoutResult>(), screen_position, scene.GetUiScreenSize());
        }

        void Drag(const ScrollRect& scroll, ScrollRectState& state, Vector2 cursor)
        {
            for (int32_t axis = 0; axis < 2; ++axis)
            {
                if (!(axis == 0 ? scroll.horizontal : scroll.vertical))
                {
                    continue;
                }
                const float target = AxisOf(state.drag_start_offset, axis) + AxisOf(cursor, axis) -
                                     AxisOf(state.drag_start_cursor, axis);
                MoveContent(state, axis, target - AxisOf(state.offset, axis));
                const float overflow = FindScrollOverflow(scroll, state.content_bounds, state.view_rect, axis);
                const float rubber = scroll.movement_type == ScrollMovementType::Elastic
                                         ? RubberDelta(overflow, AxisOf(state.view_rect.size, axis))
                                         : 0.0f;
                MoveContent(state, axis, overflow - rubber);
            }
        }

        [[nodiscard]] std::optional<Entity> FindPressed(Scene& scene)
        {
            std::optional<Entity> pressed;
            scene.ForEach<ScrollRectState>([&pressed](Entity entity) {
                if (entity.Read<ScrollRectState>().is_pressed)
                {
                    pressed = entity;
                }
            });
            return pressed;
        }

        [[nodiscard]] bool CanKeepPress(Entity entity)
        {
            return entity.Read<ScrollRect>().enabled && entity.Read<ScrollRectState>().has_bounds &&
                   entity.Has<UiLayoutResult>() && entity.Read<UiLayoutResult>().visible;
        }

        void UpdateDrag(Scene& scene, UiPointer& pointer)
        {
            std::optional<Entity> pressed = FindPressed(scene);
            // left_down も見る。一時停止のあいだに離したフレームは、left_released に出ない。
            if (pressed && (pointer.left_released || !pointer.left_down || !CanKeepPress(*pressed)))
            {
                EndPress(pressed->Get<ScrollRectState>());
                pressed.reset();
            }
            if (pointer.left_pressed)
            {
                if (const std::optional<Entity> target = FindScrollRect(scene, pointer.hit, true))
                {
                    ScrollRectState& state = target->Get<ScrollRectState>();
                    // 流れている中身を、押して止める。
                    state.velocity = {};
                    // 1 フレームの中で押して離したときは、押したままにしない。
                    if (pointer.left_down)
                    {
                        state.is_pressed = true;
                        state.press_screen_position = pointer.screen_position;
                        pressed = target;
                    }
                }
            }
            if (!pressed)
            {
                return;
            }

            ScrollRectState& state = pressed->Get<ScrollRectState>();
            if (!state.is_dragging &&
                std::hypot(pointer.screen_position.x - state.press_screen_position.x,
                           pointer.screen_position.y - state.press_screen_position.y) < DRAG_THRESHOLD_PIXELS)
            {
                return;
            }
            const std::optional<Vector2> cursor = FindCursor(scene, state, pointer.screen_position);
            if (!cursor)
            {
                return;
            }
            if (state.is_dragging)
            {
                Drag(pressed->Read<ScrollRect>(), state, *cursor);
                return;
            }
            // 始めるまでの移動は、中身に入れない。
            state.is_dragging = true;
            state.drag_start_cursor = *cursor;
            state.drag_start_offset = state.offset;
            // 中のボタンを、押されたことにしない。
            pointer.pressed_selectable = Guid{};
        }
    }

    SDENGINE_RUNTIME_ONLY_COMPONENT(ScrollRectState, ClassId::Script)
    SDENGINE_SYSTEM(UiScrollSystem, FrameTiming::Initialization, .before = {"UiSelectableSystem"},
                    .after = {"UiPointerSystem"}, .run_mode = SystemRunMode::Always, .runs_first = true)

    void UiScrollSystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;
        // 回している途中で付け外しすると並びが変わるので、集めてから変える。
        this->changed.clear();
        scene.ForEach<ScrollRectState>([this](Entity entity) {
            entity.Get<ScrollRectState>().is_scrolling = false;
            if (!entity.Has<ScrollRect>())
            {
                this->changed.push_back(entity.GetGuid());
            }
        });
        for (const Guid& guid : this->changed)
        {
            scene.FindEntity(guid)->Remove<ScrollRectState>();
        }
        this->changed.clear();
        scene.ForEach<ScrollRect>([this](Entity entity) {
            if (!entity.Has<ScrollRectState>())
            {
                this->changed.push_back(entity.GetGuid());
            }
        });
        for (const Guid& guid : this->changed)
        {
            scene.FindEntity(guid)->Add(ScrollRectState{});
        }

        const UiPlayMode mode = GetUiPlayMode(context);
        if (mode == UiPlayMode::Stopped)
        {
            // 状態は UiLayoutSystem が戻す。
            return;
        }
        UiPointer& pointer = context.play_input->ui_pointer;
        if (!pointer.is_active)
        {
            // フォーカスを持ったままの一時停止だけは残す（再開したときに押したままなら、続けるため）。
            if (mode != UiPlayMode::Paused || !context.play_input->has_focus)
            {
                EndAllPresses(scene);
            }
            return;
        }

        if (pointer.wheel_steps != 0.0f)
        {
            if (const std::optional<Entity> target = FindScrollRect(scene, pointer.hit, false))
            {
                Scroll(target->Read<ScrollRect>(), target->Get<ScrollRectState>(), pointer.wheel_steps);
            }
        }
        UpdateDrag(scene, pointer);
    }
}
