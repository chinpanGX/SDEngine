#pragma once

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 再生中に、操作の部品（Button、Toggle、Slider）の値を Text に出す見本。
    // 押した回数、Toggle の入り切り、Slider の値を、それぞれの Text に書く。
    // 参照が空か、指す先に要るコンポーネントが無い部品は、その行だけを飛ばす。
    struct UiControlsDemo
    {
        EntityRef button;
        EntityRef toggle;
        EntityRef slider;
        EntityRef button_text;
        EntityRef toggle_text;
        EntityRef slider_text;
    };
}
