#include "pch.h"
#include "Scene/Hierarchy.h"

#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    // 親子と並び順は、型情報（schema.json）には出さず、命令と全体送りで運ぶ（Q-ECS-05）。
    SDENGINE_RUNTIME_ONLY_COMPONENT(Parent, ClassId::Script)
    SDENGINE_RUNTIME_ONLY_COMPONENT(Children, ClassId::Script)
}
