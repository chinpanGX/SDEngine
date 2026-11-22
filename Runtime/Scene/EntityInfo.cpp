#include "pch.h"
#include "Scene/EntityInfo.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    // ファイルでは GameObject のドキュメントなので、クラス ID は GameObject（1）にする。
    SDENGINE_COMPONENT(EntityInfo, "Core", ClassId::GameObject, SDENGINE_FIELD(name), SDENGINE_FIELD(is_active),
                       SDENGINE_FIELD(tag_string), SDENGINE_FIELD(layer), SDENGINE_FIELD(static_editor_flags))
}
