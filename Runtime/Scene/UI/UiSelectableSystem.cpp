#include "pch.h"
#include "Scene/UI/UiSelectableSystem.h"

#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/UI/Button.h"
#include "Scene/UI/InputField.h"
#include "Scene/UI/Scrollbar.h"
#include "Scene/UI/Selectable.h"
#include "Scene/UI/SelectableState.h"
#include "Scene/UI/Slider.h"
#include "Scene/UI/Toggle.h"
#include "Scene/UI/UiLayoutResult.h"

namespace SDEngine::Scene
{
    namespace
    {
        [[nodiscard]] bool IsInteractable(Scene& scene, const Guid& guid)
        {
            const std::optional<Entity> entity = scene.FindEntity(guid);
            if (!entity)
            {
                return false;
            }
            const SelectableSettings* settings = FindSelectable(*entity);
            return settings != nullptr && settings->interactable;
        }

        // 押している部品が、まだ押せる所にあるか。visible は、前のフレームの配置の値。
        [[nodiscard]] bool IsOnScreen(Scene& scene, const Guid& guid)
        {
            const std::optional<Entity> entity = scene.FindEntity(guid);
            return entity && FindSelectable(*entity) != nullptr && entity->Has<UiLayoutResult>() &&
                   entity->Read<UiLayoutResult>().visible;
        }

        template <typename T> void AddMissingStates(Scene& scene)
        {
            scene.ForEach<T>([](Entity entity) {
                if (entity.Read<T>().enabled && !entity.Has<SelectableState>())
                {
                    entity.Add(SelectableState{});
                }
            });
        }

        // 押す判定をして、マウスの下にある部品を返す。
        Guid UpdatePress(Scene& scene, UiPointer& pointer)
        {
            const Guid over = FindSelectableAncestor(scene, pointer.hit);
            Guid& pressed = pointer.pressed_selectable;
            if (pressed != Guid{} && !IsOnScreen(scene, pressed))
            {
                pressed = Guid{};
            }
            pointer.active_selectable = pressed;

            const auto release = [&]() {
                if (pressed == Guid{})
                {
                    return;
                }
                if (over == pressed && IsInteractable(scene, pressed))
                {
                    scene.FindEntity(pressed)->Get<SelectableState>().is_clicked = true;
                }
                pressed = Guid{};
            };
            if (pointer.left_released)
            {
                release();
            }
            if (pointer.left_pressed)
            {
                if (over != Guid{} && IsInteractable(scene, over))
                {
                    pressed = over;
                    pointer.active_selectable = over;
                    pointer.has_press_started = true;
                }
                // 1 フレームの中で押して離したときは、離したことが left_released に出ない並びがある。
                if (!pointer.left_down)
                {
                    release();
                }
            }
            // 一時停止のあいだに離したときなど、離したフレームを見ていないとき。
            if (!pointer.left_down)
            {
                pressed = Guid{};
            }
            return over;
        }
    }

    SDENGINE_SYSTEM(UiSelectableSystem, FrameTiming::Initialization, .after = {"UiPointerSystem"},
                    .run_mode = SystemRunMode::Always, .runs_first = true)

    void UiSelectableSystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;
        // 押す判定をしないフレームでも、前のフレームの印は消す（1 フレームだけ真にするため）。
        this->removed.clear();
        scene.ForEach<SelectableState>([this](Entity entity) {
            const SelectableState& state = entity.Read<SelectableState>();
            if (state.is_clicked || state.is_changed_by_user)
            {
                SelectableState& writable = entity.Get<SelectableState>();
                writable.is_clicked = false;
                writable.is_changed_by_user = false;
            }
            if (FindSelectable(entity) == nullptr)
            {
                this->removed.push_back(entity.GetGuid());
            }
        });
        // 回している途中で消すと並びが変わるので、あとで消す。
        for (const Guid& guid : this->removed)
        {
            scene.FindEntity(guid)->Remove<SelectableState>();
        }
        AddMissingStates<Button>(scene);
        AddMissingStates<Toggle>(scene);
        AddMissingStates<Slider>(scene);
        AddMissingStates<Scrollbar>(scene);
        AddMissingStates<InputField>(scene);

        UiPointer* pointer = context.play_input != nullptr ? &context.play_input->ui_pointer : nullptr;
        Guid over;
        Guid pressed;
        bool holds_state = false;
        if (pointer != nullptr)
        {
            pointer->active_selectable = Guid{};
            pointer->has_press_started = false;
            if (pointer->is_active)
            {
                over = UpdatePress(scene, *pointer);
                pressed = pointer->pressed_selectable;
            }
            else
            {
                // 押している部品を残すか消すかは、UiPointerSystem が captured と同じ分け方で済ませている。
                holds_state = GetUiPlayMode(context) == UiPlayMode::Paused;
            }
        }
        if (holds_state)
        {
            return;
        }

        scene.ForEach<SelectableState>([&](Entity entity) {
            const Guid guid = entity.GetGuid();
            SelectableVisualState visual_state = SelectableVisualState::Normal;
            if (!FindSelectable(entity)->interactable)
            {
                visual_state = SelectableVisualState::Disabled;
            }
            else if (guid == pressed)
            {
                visual_state = SelectableVisualState::Pressed;
            }
            else if (guid == over)
            {
                visual_state = SelectableVisualState::Highlighted;
            }
            if (entity.Read<SelectableState>().visual_state != visual_state)
            {
                entity.Get<SelectableState>().visual_state = visual_state;
            }
        });
    }
}
