#pragma once

#include "Core/Reflection/ValueTypes.h"
#include "Scene/UI/Selectable.h"

namespace SDEngine::Scene
{
    // 押すたびに is_on が反対になる部品。操作で変わったフレームだけ、WasChangedByUser が真になる。
    struct Toggle : SelectableSettings
    {
        bool is_on = false;
        // 印。is_on が真のときだけ見える。
        EntityRef graphic;
        // Toggle Group を持つエンティティ。同じグループの中では、1 つだけがオンになる。
        EntityRef group;
    };
}
