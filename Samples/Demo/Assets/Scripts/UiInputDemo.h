#pragma once

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 再生中に、Input Field で確定した名前を使って、あいさつの文を Text に出す見本。
    // 名前が空のまま確定したときは、文を変えない。
    // 参照が空か、指す先に要るコンポーネント（InputField、Text）が無ければ、何もしない。
    struct UiInputDemo
    {
        EntityRef input_field;
        EntityRef greeting_text;
    };
}
