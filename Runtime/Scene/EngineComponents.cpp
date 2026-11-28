#include "pch.h"

#include "Scene/Component.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    // digest と保存の対象外。GUID は GameObject のドキュメントの m_EntityGuid に持つ。
    SDENGINE_RUNTIME_ONLY_COMPONENT(EntityGuid, ClassId::Script)
}
