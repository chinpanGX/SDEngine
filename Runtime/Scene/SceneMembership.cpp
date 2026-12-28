#include "pch.h"
#include "Scene/SceneMembership.h"

#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    // 実行中だけの印なので、型情報（schema.json）には出さない。
    SDENGINE_RUNTIME_ONLY_COMPONENT(SceneMembership, ClassId::Script)
}
