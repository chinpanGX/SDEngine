#pragma once

#include <cstdint>
#include <string>

#include "Core/Reflection/ValueTypes.h"
#include "Scene/UI/Selectable.h"
#include "Scene/UI/TextEditor.h"

namespace SDEngine::Scene
{
    // 文字を入力する部品。字は、Text Component の Text のフォント、大きさ、揃えで出す。
    // Text Component の Text::text は使わない。
    struct InputField : SelectableSettings
    {
        // UTF-8。改行は \n。スクリプトが書き換えてもよい。
        std::string text;
        EntityRef text_component;
        // text が空で、入力中でないときだけ見せる。
        EntityRef placeholder;
        // UTF-16 の単位の数。0 は上限なし。
        int32_t character_limit = 0;
        InputContentType content_type = InputContentType::Standard;
        InputLineType line_type = InputLineType::SingleLine;
        // 真でも入力を始められる（選択とコピーのため）。
        bool read_only = false;
    };
}
