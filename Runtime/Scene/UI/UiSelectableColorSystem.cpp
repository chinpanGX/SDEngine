#include "pch.h"
#include "Scene/UI/UiSelectableColorSystem.h"

#include <algorithm>
#include <cmath>

#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/UI/Image.h"
#include "Scene/UI/Selectable.h"
#include "Scene/UI/SelectableState.h"
#include "Scene/UI/Text.h"
#include "Scene/UI/UiGraphicTint.h"

namespace SDEngine::Scene
{
    namespace
    {
        [[nodiscard]] const Color& GetStateColor(const SelectableSettings& settings, SelectableVisualState state)
        {
            switch (state)
            {
            case SelectableVisualState::Highlighted:
                return settings.highlighted_color;
            case SelectableVisualState::Pressed:
                return settings.pressed_color;
            case SelectableVisualState::Disabled:
                return settings.disabled_color;
            case SelectableVisualState::Normal:
                break;
            }
            return settings.normal_color;
        }

        [[nodiscard]] Color Lerp(const Color& from, const Color& to, float t)
        {
            return {from.r + (to.r - from.r) * t, from.g + (to.g - from.g) * t, from.b + (to.b - from.b) * t,
                    from.a + (to.a - from.a) * t};
        }

        void AdvanceColor(SelectableState& state, const SelectableSettings& settings, UiPlayMode mode,
                          float delta_seconds)
        {
            const Color& target = GetStateColor(settings, state.visual_state);
            if (!state.has_color || mode == UiPlayMode::Stopped)
            {
                state.fade_from = target;
                state.fade_to = target;
                state.current_color = target;
                state.fade_elapsed = 0.0f;
                state.has_color = true;
                return;
            }
            if (mode == UiPlayMode::Paused)
            {
                return;
            }
            if (target != state.fade_to)
            {
                state.fade_from = state.current_color;
                state.fade_to = target;
                state.fade_elapsed = 0.0f;
            }
            if (state.fade_from == state.fade_to)
            {
                return;
            }
            const float duration = settings.fade_duration;
            const bool is_immediate = !std::isfinite(duration) || duration <= 0.0f;
            state.fade_elapsed += delta_seconds;
            const float t = is_immediate ? 1.0f : std::min(state.fade_elapsed / duration, 1.0f);
            if (t >= 1.0f)
            {
                // 着いたら始めの色もそろえる。あとで Fade Duration を長くしても、色が前の色へ戻らない。
                // 経過時間も 0 に戻す（止まっている部品で、値が増え続けないように）。
                state.fade_from = state.fade_to;
                state.current_color = state.fade_to;
                state.fade_elapsed = 0.0f;
                return;
            }
            state.current_color = Lerp(state.fade_from, state.fade_to, t);
        }
    }

    SDENGINE_SYSTEM(UiSelectableColorSystem, FrameTiming::Presentation, .before = {"UiLayoutSystem"},
                    .run_mode = SystemRunMode::Always)

    void UiSelectableColorSystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;
        const UiPlayMode mode = GetUiPlayMode(context);
        const float delta_seconds = context.time.unscaled_delta_seconds;
        scene.ForEach<SelectableState>([&](Entity entity) {
            const SelectableSettings* settings = FindSelectable(entity);
            if (settings == nullptr)
            {
                return;
            }
            SelectableState& state = entity.Get<SelectableState>();
            AdvanceColor(state, *settings, mode, delta_seconds);

            const std::optional<Entity> graphic = scene.FindEntity(settings->target_graphic.guid);
            if (!graphic || (!graphic->Has<Image>() && !graphic->Has<Text>()))
            {
                return;
            }
            if (!graphic->Has<UiGraphicTint>())
            {
                graphic->Add(UiGraphicTint{});
            }
            // 同じ Target Graphic を指す部品が複数あるときは、掛け合わせずに、あとに書いた値にする。
            UiGraphicTint& tint = graphic->Get<UiGraphicTint>();
            tint.color = state.current_color;
            tint.has_color = true;
        });

        // このフレームに書かれなかった値を元に戻す（部品が消えた、Target Graphic を替えた、など）。
        this->removed.clear();
        scene.ForEach<UiGraphicTint>([this](Entity entity) {
            UiGraphicTint& tint = entity.Get<UiGraphicTint>();
            if (!tint.has_color)
            {
                tint.color = Color{1.0f, 1.0f, 1.0f, 1.0f};
            }
            if (!tint.has_hidden)
            {
                tint.is_hidden = false;
            }
            if (!tint.has_color && !tint.has_hidden)
            {
                this->removed.push_back(entity.GetGuid());
            }
            tint.has_color = false;
            tint.has_hidden = false;
        });
        for (const Guid& guid : this->removed)
        {
            scene.FindEntity(guid)->Remove<UiGraphicTint>();
        }
    }
}
