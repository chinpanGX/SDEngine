#include "pch.h"
#include "Scene/UI/UiSliderSystem.h"

#include <algorithm>
#include <cmath>

#include "Scene/ComponentRegistration.h"
#include "Scene/Hierarchy.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/UI/Selectable.h"
#include "Scene/UI/SelectableState.h"
#include "Scene/UI/Slider.h"
#include "Scene/UI/SliderMath.h"
#include "Scene/UI/SliderState.h"
#include "Scene/UI/UiHitTest.h"
#include "Scene/UI/UiLayoutResult.h"

namespace SDEngine::Scene
{
    namespace
    {
        // 塗りかつまみの親。配置が無ければ空。
        [[nodiscard]] std::optional<Entity> FindPartArea(Scene& scene, const Guid& part)
        {
            const std::optional<Entity> entity = scene.FindEntity(part);
            if (!entity || !entity->Has<Parent>())
            {
                return std::nullopt;
            }
            const std::optional<Entity> parent = scene.FindEntity(entity->Read<Parent>().parent);
            return parent && parent->Has<UiLayoutResult>() ? parent : std::nullopt;
        }

        // 塗りとつまみの位置を決めている四角の中での、マウスの割合。
        [[nodiscard]] std::optional<float> FindPointerRatio(Scene& scene, const Slider& slider, Vector2 screen_position)
        {
            std::optional<Entity> area = FindPartArea(scene, slider.handle_rect.guid);
            if (!area)
            {
                area = FindPartArea(scene, slider.fill_rect.guid);
            }
            if (!area)
            {
                return std::nullopt;
            }
            const UiLayoutResult& layout = area->Read<UiLayoutResult>();
            const std::optional<Vector2> local =
                CanvasToLocal(layout, ScreenToCanvas(screen_position, scene.GetUiScreenSize(), layout.scale_factor));
            return local ? GetPointerRatio(layout.rect, *local, slider.direction) : std::nullopt;
        }

        [[nodiscard]] bool IsSelfOrDescendant(Scene& scene, const Guid& guid, const Guid& ancestor)
        {
            std::optional<Entity> entity = scene.FindEntity(guid);
            while (entity)
            {
                if (entity->GetGuid() == ancestor)
                {
                    return true;
                }
                entity = entity->Has<Parent>() ? scene.FindEntity(entity->Read<Parent>().parent) : std::nullopt;
            }
            return false;
        }

        void Drag(Scene& scene, Entity entity, const UiPointer& pointer)
        {
            const Slider& slider = entity.Read<Slider>();
            SliderState& state = entity.Get<SliderState>();
            if (pointer.has_press_started)
            {
                state = SliderState{};
            }
            const std::optional<float> ratio = FindPointerRatio(scene, slider, pointer.screen_position);
            if (!ratio)
            {
                return;
            }
            if (pointer.has_press_started && IsSelfOrDescendant(scene, pointer.hit, slider.handle_rect.guid))
            {
                // つまみを押しただけでは、値を変えない。
                state.grab_offset = *ratio - GetSliderRatio(slider);
                state.previous_ratio = ratio;
                return;
            }
            // マウスが動いていなければ、スクリプトが書いた値を残す。
            if (state.previous_ratio == ratio)
            {
                return;
            }
            state.previous_ratio = ratio;

            const float width = slider.max_value - slider.min_value;
            if (!std::isfinite(width))
            {
                return;
            }
            const float new_ratio = std::clamp(*ratio - state.grab_offset, 0.0f, 1.0f);
            const float value = SanitizeSliderValue(slider, slider.min_value + width * new_ratio);
            if (value != slider.value)
            {
                entity.Get<Slider>().value = value;
                entity.Get<SelectableState>().is_changed_by_user = true;
            }
        }
    }

    SDENGINE_RUNTIME_ONLY_COMPONENT(SliderState, ClassId::Script)
    SDENGINE_SYSTEM(UiSliderSystem, FrameTiming::Initialization, .after = {"UiSelectableSystem"},
                    .run_mode = SystemRunMode::Always, .runs_first = true)

    void UiSliderSystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;
        // 回している途中で付け外しすると並びが変わるので、集めてから変える。
        this->changed.clear();
        scene.ForEach<SliderState>([this](Entity entity) {
            if (!entity.Has<Slider>())
            {
                this->changed.push_back(entity.GetGuid());
            }
        });
        for (const Guid& guid : this->changed)
        {
            scene.FindEntity(guid)->Remove<SliderState>();
        }
        this->changed.clear();
        scene.ForEach<Slider>([this](Entity entity) {
            if (!entity.Has<SliderState>())
            {
                this->changed.push_back(entity.GetGuid());
            }
        });
        for (const Guid& guid : this->changed)
        {
            scene.FindEntity(guid)->Add(SliderState{});
        }

        if (GetUiPlayMode(context) != UiPlayMode::Playing)
        {
            return;
        }
        const UiPointer& pointer = context.play_input->ui_pointer;
        const std::optional<Entity> active = scene.FindEntity(pointer.active_selectable);
        // 同じエンティティのほかの部品が押されたときに、無効の Slider を変えない。
        if (active && active->Has<Slider>() && active->Read<Slider>().enabled && active->Read<Slider>().interactable)
        {
            Drag(scene, *active, pointer);
        }
    }
}
