#pragma once

#include <cstdint>
#include <span>

#include "Scene/UI/LayoutGroup.h"

namespace SDEngine::Scene
{
    // 1 つの軸の Min、Preferred、Flexible。
    struct UiAxisSizes
    {
        float min = 0.0f;
        float preferred = 0.0f;
        float flexible = 0.0f;
    };

    struct UiAxisPlacement
    {
        // 親の左か上の端から。
        float offset = 0.0f;
        float size = 0.0f;
    };

    struct UiAxisChild
    {
        UiAxisSizes sizes;
        // Control Child Size が偽のときの大きさ。
        float fixed_size = 0.0f;
    };

    struct UiAxisRule
    {
        // 左か上。
        float padding_begin = 0.0f;
        // 右か下。
        float padding_end = 0.0f;
        float spacing = 0.0f;
        // 0、0.5、1。
        float alignment = 0.0f;
        bool control_size = false;
        bool force_expand = false;
        // 並べる向きの軸か。
        bool is_main_axis = false;
    };

    // 軸は 0 が X、1 が Y。Y は、上が 0、下が 1。
    [[nodiscard]] float GetAlignment(LayoutChildAlignment alignment, int32_t axis) noexcept;

    // 子の合計。並べる向きは足し、反対の向きは最大を取る。合計と、PlaceLinearAxis の位置と大きさは、
    // Unity 6000.6.10f1（uGUI 2.6.0）の Horizontal と Vertical の Layout Group を動かして測った値と合う
    // （項目を混ぜた 8000 組）。有限でない値は 0 とみなす。
    [[nodiscard]] UiAxisSizes SumLinearAxis(const UiAxisRule& rule, std::span<const UiAxisChild> children) noexcept;

    // 大きさ size の親の中に、子を置く。placements は children と同じ数。total は SumLinearAxis の結果。
    void PlaceLinearAxis(const UiAxisRule& rule, const UiAxisSizes& total, float size,
                         std::span<const UiAxisChild> children, std::span<UiAxisPlacement> placements) noexcept;
}
