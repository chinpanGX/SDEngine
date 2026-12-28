#pragma once

#include "Scene/UI/Selectable.h"

namespace SDEngine::Scene
{
    // 押せる部品。中で押して中で離したフレームだけ、WasClicked が真になる。項目は、部品に共通のものだけ。
    struct Button : SelectableSettings
    {
    };
}
