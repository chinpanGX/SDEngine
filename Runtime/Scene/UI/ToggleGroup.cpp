#include "pch.h"
#include "Scene/UI/ToggleGroup.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"
#include "Scene/Scene.h"
#include "Scene/UI/Toggle.h"
#include "Scene/UI/UiLayoutResult.h"

namespace SDEngine::Scene
{
    // Unity の Toggle Group はスクリプトなので、クラス ID も同じにする。
    SDENGINE_COMPONENT(ToggleGroup, "UI", ClassId::Script, SDENGINE_FIELD(enabled), SDENGINE_FIELD(allow_switch_off))

    std::optional<Entity> FindToggleGroup(Scene& scene, Entity toggle)
    {
        const Toggle& settings = toggle.Read<Toggle>();
        if (!settings.enabled || !toggle.Has<UiLayoutResult>() || !toggle.Read<UiLayoutResult>().visible)
        {
            return std::nullopt;
        }
        const std::optional<Entity> group = scene.FindEntity(settings.group.guid);
        if (!group || !group->Has<ToggleGroup>() || !group->Read<ToggleGroup>().enabled)
        {
            return std::nullopt;
        }
        return group;
    }
}
