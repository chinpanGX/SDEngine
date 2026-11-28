#pragma once

#include <cstdint>

namespace SDEngine::Scene
{
    // 再生中の 1、2 キーで、同じエンティティの Animator の Current Clip を切り替える印（FR-PLAY-02）。
    // 項目は持たない。書き込みは ClipKeyInputSystem が行う。
    struct ClipKeyInput
    {
        // 埋め草。型情報には載せない（保存も Inspector の表示もしない）。EnTT は空の型の値を持たず、
        // Entity::Get と Read が参照を返せないので、空にしない。
        uint8_t padding = 0;
    };
}
