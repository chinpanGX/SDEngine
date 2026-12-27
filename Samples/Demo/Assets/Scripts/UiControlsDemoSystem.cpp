#include "UiControlsDemoSystem.h"

#include <format>
#include <optional>
#include <string>
#include <utility>

#include "Scene/ComponentRegistration.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/UI/Button.h"
#include "Scene/UI/SelectableState.h"
#include "Scene/UI/Slider.h"
#include "Scene/UI/Text.h"
#include "Scene/UI/Toggle.h"
#include "UiControlsDemo.h"

namespace SDEngine::Scene
{
    SDENGINE_RUNTIME_ONLY_COMPONENT(UiControlsDemoState, ClassId::Script)

    SDENGINE_SYSTEM(UiControlsDemoSystem, FrameTiming::Simulation)

    namespace
    {
        // 参照の指す先。空の参照、無いエンティティ、T を持たないエンティティは空。
        template <typename T> std::optional<Entity> FindWith(Scene& scene, const EntityRef& reference)
        {
            if (reference.guid == Guid{})
            {
                return std::nullopt;
            }
            const std::optional<Entity> found = scene.FindEntity(reference.guid);
            return found.has_value() && found->Has<T>() ? found : std::nullopt;
        }

        // 参照の指す Text に文字を書く。Text が無ければ書かずに偽を返す（呼ぶ側は、書いた値を控えない）。
        bool Show(Scene& scene, const EntityRef& reference, std::string text)
        {
            const std::optional<Entity> target = FindWith<Text>(scene, reference);
            if (!target.has_value())
            {
                return false;
            }
            Entity(*target).Get<Text>().text = std::move(text);
            return true;
        }
    }

    void UiControlsDemoSystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;

        // ForEach の中では追加できないので、状態の無いものを先に集めてから付ける（再生の最初のフレームだけ）。
        this->missing.clear();
        scene.ForEach<UiControlsDemo>([this](Entity entity) {
            if (!entity.Has<UiControlsDemoState>())
            {
                this->missing.push_back(entity.GetGuid());
            }
        });
        for (const Guid& guid : this->missing)
        {
            scene.FindEntity(guid)->Add(UiControlsDemoState{});
        }

        scene.ForEach<UiControlsDemo>([&scene](Entity entity) {
            const UiControlsDemo& demo = entity.Read<UiControlsDemo>();
            // 書くのは、値が変わった行だけ。変わらないフレームは Get を呼ばない（世代番号を進めない）。
            UiControlsDemoState state = entity.Read<UiControlsDemoState>();
            bool changed = false;

            if (const auto button = FindWith<Button>(scene, demo.button))
            {
                if (WasClicked(*button))
                {
                    ++state.click_count;
                    changed = true;
                }
                if (state.shown_click_count != state.click_count &&
                    Show(scene, demo.button_text, std::format("Button: {}", state.click_count)))
                {
                    state.shown_click_count = state.click_count;
                    changed = true;
                }
            }
            if (const auto toggle = FindWith<Toggle>(scene, demo.toggle))
            {
                const bool is_on = toggle->Read<Toggle>().is_on;
                if (state.shown_is_on != is_on && Show(scene, demo.toggle_text, is_on ? "Toggle: On" : "Toggle: Off"))
                {
                    state.shown_is_on = is_on;
                    changed = true;
                }
            }
            if (const auto slider = FindWith<Slider>(scene, demo.slider))
            {
                const float value = slider->Read<Slider>().value;
                if (state.shown_value != value && Show(scene, demo.slider_text, std::format("Slider: {:.2f}", value)))
                {
                    state.shown_value = value;
                    changed = true;
                }
            }
            if (changed)
            {
                entity.Get<UiControlsDemoState>() = state;
            }
        });
    }
}
