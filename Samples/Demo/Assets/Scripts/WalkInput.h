#pragma once

#include <cstdint>

namespace SDEngine::Scene
{
    // 再生中に W キーを押しているあいだ、同じエンティティの Animator の Bool の Walk を真にする印。
    // 項目は持たない。書き込みは WalkInputSystem が行う。
    struct WalkInput
    {
        // 埋め草。型情報には載せない（保存も Inspector の表示もしない）。EnTT は空の型の値を持たず、
        // Entity::Get と Read が参照を返せないので、空にしない。
        uint8_t padding = 0;
    };
}
