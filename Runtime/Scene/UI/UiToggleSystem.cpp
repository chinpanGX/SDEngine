#include "pch.h"
#include "Scene/UI/UiToggleSystem.h"

#include "Scene/ComponentRegistration.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/UI/Selectable.h"
#include "Scene/UI/SelectableState.h"
#include "Scene/UI/Toggle.h"
#include "Scene/UI/ToggleGroup.h"
#include "Scene/UI/ToggleState.h"

namespace SDEngine::Scene
{
    namespace
    {
        void SetByUser(Entity toggle, bool is_on)
        {
            toggle.Get<Toggle>().is_on = is_on;
            toggle.Get<SelectableState>().is_changed_by_user = true;
        }

        void HandleClick(Scene& scene, Entity clicked)
        {
            const std::optional<Entity> group = FindToggleGroup(scene, clicked);
            const bool is_on = clicked.Read<Toggle>().is_on;
            if (is_on && group && !group->Read<ToggleGroup>().allow_switch_off)
            {
                return;
            }
            SetByUser(clicked, !is_on);
            if (is_on || !group)
            {
                return;
            }
            scene.ForEach<Toggle>([&](Entity other) {
                if (other.GetGuid() == clicked.GetGuid() || !other.Read<Toggle>().is_on)
                {
                    return;
                }
                const std::optional<Entity> other_group = FindToggleGroup(scene, other);
                if (other_group && other_group->GetGuid() == group->GetGuid())
                {
                    SetByUser(other, false);
                }
            });
        }
    }

    SDENGINE_RUNTIME_ONLY_COMPONENT(ToggleState, ClassId::Script)
    SDENGINE_SYSTEM(UiToggleSystem, FrameTiming::Initialization, .after = {"UiSelectableSystem"},
                    .run_mode = SystemRunMode::Always, .runs_first = true)

    void UiToggleSystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;
        this->removed.clear();
        scene.ForEach<ToggleState>([this](Entity entity) {
            if (!entity.Has<Toggle>())
            {
                this->removed.push_back(entity.GetGuid());
            }
        });
        // 回している途中で消すと並びが変わるので、あとで消す。
        for (const Guid& guid : this->removed)
        {
            scene.FindEntity(guid)->Remove<ToggleState>();
        }
        scene.ForEach<Toggle>([](Entity entity) {
            if (!entity.Has<ToggleState>())
            {
                entity.Add(ToggleState{.was_on = entity.Read<Toggle>().is_on});
            }
        });

        if (GetUiPlayMode(context) != UiPlayMode::Playing)
        {
            return;
        }
        scene.ForEach<Toggle>([&scene](Entity entity) {
            // 同じエンティティのほかの部品が押されたときに、無効の Toggle を変えない。
            if (entity.Read<Toggle>().enabled && WasClicked(entity))
            {
                HandleClick(scene, entity);
            }
        });
    }
}
