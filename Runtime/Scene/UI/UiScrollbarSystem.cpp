#include "pch.h"
#include "Scene/UI/UiScrollbarSystem.h"

#include <optional>

#include "Scene/ComponentRegistration.h"
#include "Scene/Hierarchy.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/ScrollMath.h"
#include "Scene/UI/Scrollbar.h"
#include "Scene/UI/Selectable.h"
#include "Scene/UI/SelectableState.h"
#include "Scene/UI/SliderMath.h"
#include "Scene/UI/UiHitTest.h"
#include "Scene/UI/UiLayoutMath.h"
#include "Scene/UI/UiLayoutResult.h"

namespace SDEngine::Scene
{
    namespace
    {
        // 前のフレームの配置でのつまみと、つまみが動く四角（つまみの親）。
        struct HandlePlace
        {
            Entity handle;
            Entity container;
            UiScreenSize screen;
            int32_t axis = 0;

            // つまみの上の点なら、つまみの中心からの差。外なら 0。つまみの局所座標が求まらなければ空。
            struct Grab
            {
                bool is_on_handle = false;
                float offset = 0.0f;
            };

            [[nodiscard]] std::optional<Grab> FindGrab(Vector2 press_cursor) const
            {
                const UiLayoutResult& layout = this->handle.Read<UiLayoutResult>();
                const std::optional<Vector2> press = ScreenToLocal(layout, press_cursor, this->screen);
                if (!press)
                {
                    return std::nullopt;
                }
                if (!Contains(layout.rect, *press))
                {
                    return Grab{};
                }
                const float center = AxisOf(layout.rect.min, this->axis) + AxisOf(layout.rect.size, this->axis) * 0.5f;
                return Grab{true, AxisOf(*press, this->axis) - center};
            }

            [[nodiscard]] std::optional<float> FindValue(const Scrollbar& scrollbar, float shown_size, Vector2 cursor,
                                                         float grab_offset) const
            {
                const UiLayoutResult& layout = this->container.Read<UiLayoutResult>();
                const std::optional<Vector2> local = ScreenToLocal(layout, cursor, this->screen);
                if (!local)
                {
                    return std::nullopt;
                }
                const float handle_size = AxisOf(this->handle.Read<UiLayoutResult>().rect.size, this->axis) -
                                          AxisOf(this->handle.Read<RectTransform>().size_delta, this->axis);
                return ComputeScrollbarDragValue(
                    AxisOf(*local, this->axis) - grab_offset, AxisOf(layout.rect.min, this->axis),
                    AxisOf(layout.rect.size, this->axis), handle_size, shown_size, IsReversed(scrollbar.direction));
            }
        };

        [[nodiscard]] std::optional<HandlePlace> FindHandlePlace(Scene& scene, const Guid& handle_entity,
                                                                 SliderDirection direction)
        {
            const std::optional<Entity> handle = scene.FindEntity(handle_entity);
            if (!handle || !handle->Has<Parent>() || !handle->Has<UiLayoutResult>() || !handle->Has<RectTransform>())
            {
                return std::nullopt;
            }
            const std::optional<Entity> container = scene.FindEntity(handle->Read<Parent>().parent);
            if (!container || !container->Has<UiLayoutResult>())
            {
                return std::nullopt;
            }
            return HandlePlace{*handle, *container, scene.GetUiScreenSize(), IsVertical(direction) ? 1 : 0};
        }

        void SetValue(Entity entity, std::optional<float> value)
        {
            if (value && *value != entity.Read<Scrollbar>().value)
            {
                entity.Get<Scrollbar>().value = *value;
                entity.Get<SelectableState>().is_changed_by_user = true;
            }
        }

        void Operate(Scene& scene, Entity entity, const UiPointer& pointer)
        {
            const Scrollbar& scrollbar = entity.Read<Scrollbar>();
            ScrollbarState& state = entity.Get<ScrollbarState>();
            const Vector2 cursor = pointer.screen_position;
            if (pointer.has_press_started)
            {
                state.press_cursor = cursor;
                state.is_dragging = false;
                state.grab_offset = 0.0f;
            }
            const std::optional<HandlePlace> place = FindHandlePlace(scene, state.handle_entity, scrollbar.direction);
            if (!place)
            {
                return;
            }
            if (state.is_dragging)
            {
                // 止めているあいだは求め直さない。丸めの差で値が変わり続けるのと、スクリプトが書いた値を消すのを防ぐ。
                if (cursor == state.last_cursor)
                {
                    return;
                }
            }
            else
            {
                const std::optional<HandlePlace::Grab> grab = place->FindGrab(state.press_cursor);
                if (!grab)
                {
                    return;
                }
                if (cursor == state.press_cursor)
                {
                    // 押したままつまみが離れたら、押した所へ戻す。そのため、押したフレームのあとも見る。
                    if (!grab->is_on_handle)
                    {
                        SetValue(entity, place->FindValue(scrollbar, state.shown_size, cursor, 0.0f));
                    }
                    return;
                }
                state.grab_offset = grab->offset;
            }
            const std::optional<float> value = place->FindValue(scrollbar, state.shown_size, cursor, state.grab_offset);
            if (!value)
            {
                return;
            }
            state.is_dragging = true;
            state.last_cursor = cursor;
            SetValue(entity, value);
        }
    }

    SDENGINE_RUNTIME_ONLY_COMPONENT(ScrollbarState, ClassId::Script)
    SDENGINE_SYSTEM(UiScrollbarSystem, FrameTiming::Initialization, .after = {"UiSelectableSystem"},
                    .run_mode = SystemRunMode::Always, .runs_first = true)

    void UiScrollbarSystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;
        // 回している途中で付け外しすると並びが変わるので、集めてから変える。
        this->changed.clear();
        scene.ForEach<ScrollbarState>([this](Entity entity) {
            if (!entity.Has<Scrollbar>())
            {
                this->changed.push_back(entity.GetGuid());
            }
        });
        for (const Guid& guid : this->changed)
        {
            scene.FindEntity(guid)->Remove<ScrollbarState>();
        }
        this->changed.clear();
        scene.ForEach<Scrollbar>([this](Entity entity) {
            if (!entity.Has<ScrollbarState>())
            {
                this->changed.push_back(entity.GetGuid());
            }
        });
        for (const Guid& guid : this->changed)
        {
            scene.FindEntity(guid)->Add(ScrollbarState{});
        }

        if (GetUiPlayMode(context) != UiPlayMode::Playing)
        {
            return;
        }
        const UiPointer& pointer = context.play_input->ui_pointer;
        // 一時停止のあいだに離したあとの、再開した最初のフレームでは動かさない。
        if (!pointer.left_down && !pointer.left_released && !pointer.has_press_started)
        {
            return;
        }
        const std::optional<Entity> active = scene.FindEntity(pointer.active_selectable);
        // 同じエンティティのほかの部品が押されたときに、無効の Scrollbar を変えない。
        if (active && active->Has<Scrollbar>() && active->Read<Scrollbar>().enabled &&
            active->Read<Scrollbar>().interactable)
        {
            Operate(scene, *active, pointer);
        }
    }
}
