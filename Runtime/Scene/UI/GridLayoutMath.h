#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"
#include "Scene/UI/LayoutGroup.h"
#include "Scene/UI/LayoutGroupMath.h"

namespace SDEngine::Scene
{
    struct GridCells
    {
        uint32_t columns = 1;
        uint32_t rows = 1;
        // Start Axis の向きに、続けて並べる数。
        uint32_t per_main_axis = 1;
        uint32_t child_count = 0;
        // 後ろから数えて、Constraint の数を守るために置き直す子の数。
        uint32_t moved_count = 0;
        // 親の左上から見た、格子の左上。Y は下が正。
        Vector2 start;
    };

    // 子の位置と合計は、Unity 6000.6.10f1（uGUI 2.6.0）の Grid Layout Group を動かして測った値と合う（子 0〜60、
    // Constraint Count 1〜12。列ごとの子の数は、子 0〜399、Constraint Count 1〜40）。
    // 有限でない値は、成分ごとに 0 とみなす。合計は、Constraint が Fixed で子が無いとき、負にもなる。
    // 合わないのは、Flexible で子が無いときの Preferred の幅だけ。Unity は Min より小さい値を返す。ここでは Min
    // 以上にする。
    [[nodiscard]] UiAxisSizes SumGridWidth(const GridLayoutGroup& grid, uint32_t child_count) noexcept;
    [[nodiscard]] UiAxisSizes SumGridHeight(const GridLayoutGroup& grid, uint32_t child_count, float width) noexcept;

    // size は Grid の四角の大きさ。
    [[nodiscard]] GridCells ComputeGridCells(const GridLayoutGroup& grid, uint32_t child_count, Vector2 size) noexcept;

    // 親の左上から見た、子の左上。Y は下が正。
    [[nodiscard]] Vector2 GetGridCellOffset(const GridLayoutGroup& grid, const GridCells& cells,
                                            uint32_t index) noexcept;
}
