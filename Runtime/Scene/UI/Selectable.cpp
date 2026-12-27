#include "pch.h"
#include "Scene/UI/Selectable.h"

#include "Scene/ComponentRegistration.h"
#include "Scene/Hierarchy.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/UI/Button.h"
#include "Scene/UI/SelectableState.h"
#include "Scene/UI/UiGraphicTint.h"

namespace SDEngine::Scene
{
    SDENGINE_RUNTIME_ONLY_COMPONENT(SelectableState, ClassId::Script)
    SDENGINE_RUNTIME_ONLY_COMPONENT(UiGraphicTint, ClassId::Script)

    const SelectableSettings* FindSelectable(Entity entity)
    {
        if (entity.Has<Button>())
        {
            const Button& button = entity.Read<Button>();
            if (button.enabled)
            {
                return &button;
            }
        }
        return nullptr;
    }

    Guid FindSelectableAncestor(Scene& scene, const Guid& entity)
    {
        Guid guid = entity;
        while (guid != Guid{})
        {
            const std::optional<Entity> found = scene.FindEntity(guid);
            if (!found)
            {
                break;
            }
            if (FindSelectable(*found) != nullptr)
            {
                return guid;
            }
            guid = found->Has<Parent>() ? found->Read<Parent>().parent : Guid{};
        }
        return Guid{};
    }

    UiPlayMode GetUiPlayMode(const SystemContext& context)
    {
        if (context.play_input == nullptr)
        {
            return UiPlayMode::Stopped;
        }
        if (context.is_playing)
        {
            return UiPlayMode::Playing;
        }
        return context.play_input->play_state == PlayState::Paused ? UiPlayMode::Paused : UiPlayMode::Stopped;
    }
}
