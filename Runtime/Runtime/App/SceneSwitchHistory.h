#pragma once

#include <cstdint>

namespace SDEngine::App
{
    struct SceneView;

    // シーンの切り替えの回数 switch_count が、控え seen_switch_count と違えば、窓の全部のビューの描画の履歴を捨て、
    // 控えを直し、true を返す。同じなら何もしない。切り替えたフレームの知らせではなく回数で比べるのは、描画を
    // 飛ばしたフレームに切り替わっても、次に描くフレームで捨てるため。そのフレームのどの描画よりも前に呼ぶ。
    [[nodiscard]] bool DiscardHistoryAfterSwitch(SceneView& view, uint32_t switch_count, uint32_t& seen_switch_count);
}
