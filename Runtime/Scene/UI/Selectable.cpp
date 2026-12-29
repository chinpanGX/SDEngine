#include "pch.h"
#include "Scene/UI/Selectable.h"

#include "Scene/ComponentRegistration.h"
#include "Scene/Hierarchy.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/UI/Button.h"
#include "Scene/UI/InputField.h"
#include "Scene/UI/Scrollbar.h"
#include "Scene/UI/SelectableState.h"
#include "Scene/UI/Slider.h"
#include "Scene/UI/Toggle.h"
#include "Scene/UI/UiGraphicTint.h"

namespace SDEngine::Scene
{
    SDENGINE_RUNTIME_ONLY_COMPONENT(SelectableState, ClassId::Script)
    SDENGINE_RUNTIME_ONLY_COMPONENT(UiGraphicTint, ClassId::Script)

    namespace
    {
        template <typename T> [[nodiscard]] const SelectableSettings* FindEnabled(Entity entity)
        {
            return entity.Has<T>() && entity.Read<T>().enabled ? &entity.Read<T>() : nullptr;
        }
    }

    const SelectableSettings* FindSelectable(Entity entity)
    {
        if (const SelectableSettings* button = FindEnabled<Button>(entity))
        {
            return button;
        }
        if (const SelectableSettings* toggle = FindEnabled<Toggle>(entity))
        {
            return toggle;
        }
        if (const SelectableSettings* slider = FindEnabled<Slider>(entity))
        {
            return slider;
        }
        if (const SelectableSettings* scrollbar = FindEnabled<Scrollbar>(entity))
        {
            return scrollbar;
        }
        return FindEnabled<InputField>(entity);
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
