#include "pch.h"
#include "Scene/UI/GridLayoutMath.h"

#include <algorithm>
#include <cmath>

namespace SDEngine::Scene
{
    namespace
    {
        // 割り切れる値が、float の誤差で 1 つずれないようにする。値は Unity と同じ。
        constexpr float ROUNDING_MARGIN = 0.001f;

        float Finite(float value) noexcept
        {
            return std::isfinite(value) ? value : 0.0f;
        }

        // 1 つの軸の値。有限でない値は、もう 0 にしてある。
        struct GridAxisRule
        {
            float padding_begin = 0.0f;
            float padding = 0.0f;
            float cell = 0.0f;
            float spacing = 0.0f;
        };

        GridAxisRule MakeAxisRule(const GridLayoutGroup& grid, int32_t axis) noexcept
        {
            const bool is_x = axis == 0;
            const float begin = static_cast<float>(is_x ? grid.padding_left : grid.padding_top);
            const float end = static_cast<float>(is_x ? grid.padding_right : grid.padding_bottom);
            return {.padding_begin = begin,
                    .padding = begin + end,
                    .cell = Finite(is_x ? grid.cell_size.x : grid.cell_size.y),
                    .spacing = Finite(is_x ? grid.spacing.x : grid.spacing.y)};
        }

        uint32_t GetConstraintCount(const GridLayoutGroup& grid) noexcept
        {
            return static_cast<uint32_t>(std::max(grid.constraint_count, 1));
        }

        uint32_t DivideRoundUp(uint32_t value, uint32_t divisor) noexcept
        {
            return value / divisor + (value % divisor != 0 ? 1 : 0);
        }

        // 合計に使う、Fixed の反対の軸の数。
        float CountOtherAxis(uint32_t child_count, uint32_t constraint_count) noexcept
        {
            return std::ceil(static_cast<float>(child_count) / static_cast<float>(constraint_count) - ROUNDING_MARGIN);
        }

        // size に入る Cell の数。1 から child_count まで。
        uint32_t CountFitting(const GridAxisRule& rule, float size, uint32_t child_count) noexcept
        {
            const float count =
                std::floor((Finite(size) - rule.padding + rule.spacing + ROUNDING_MARGIN) / (rule.cell + rule.spacing));
            // 商は uint32_t の範囲を超えることがあるので、変換の前に切る。
            if (!(count > 1.0f))
            {
                return 1;
            }
            return count < static_cast<float>(child_count) ? static_cast<uint32_t>(count) : std::max(child_count, 1u);
        }

        float SumAxis(const GridAxisRule& rule, float count) noexcept
        {
            return rule.padding + (rule.cell + rule.spacing) * count - rule.spacing;
        }

        // Constraint で指定した数の行（Vertical なら列）が埋まらないときに、後ろから動かす子の数。
        uint32_t CountMoved(uint32_t child_count, uint32_t constraint_count, uint32_t per_main_axis) noexcept
        {
            const uint32_t line_count = DivideRoundUp(child_count, per_main_axis);
            if (child_count <= constraint_count || line_count >= constraint_count)
            {
                return 0;
            }
            const uint32_t missing = constraint_count - line_count;
            // ここに来るのは per_main_axis が 2 以上のときだけなので、0 では割らない。
            return missing + missing / (per_main_axis - 1) + (child_count % per_main_axis == 1 ? 1 : 0);
        }
    }

    UiAxisSizes SumGridWidth(const GridLayoutGroup& grid, uint32_t child_count) noexcept
    {
        float min_count = 1.0f;
        float preferred_count = std::ceil(std::sqrt(static_cast<float>(child_count)));
        if (grid.constraint == GridConstraint::FixedColumnCount)
        {
            min_count = preferred_count = static_cast<float>(GetConstraintCount(grid));
        }
        else if (grid.constraint == GridConstraint::FixedRowCount)
        {
            min_count = preferred_count = CountOtherAxis(child_count, GetConstraintCount(grid));
        }
        const GridAxisRule rule = MakeAxisRule(grid, 0);
        UiAxisSizes total;
        total.min = SumAxis(rule, min_count);
        total.preferred = std::max(SumAxis(rule, preferred_count), total.min);
        return total;
    }

    UiAxisSizes SumGridHeight(const GridLayoutGroup& grid, uint32_t child_count, float width) noexcept
    {
        const GridAxisRule rule = MakeAxisRule(grid, 1);
        float total = 0.0f;
        if (grid.constraint == GridConstraint::FixedColumnCount)
        {
            total = SumAxis(rule, CountOtherAxis(child_count, GetConstraintCount(grid)));
        }
        else if (grid.constraint == GridConstraint::FixedRowCount)
        {
            total = SumAxis(rule, static_cast<float>(GetConstraintCount(grid)));
        }
        else
        {
            const GridAxisRule horizontal = MakeAxisRule(grid, 0);
            // 格子の計算と違い、間隔が 0 以下なら 1 列とみなす（Unity と同じ）。
            const uint32_t columns =
                horizontal.cell + horizontal.spacing <= 0.0f ? 1 : CountFitting(horizontal, width, child_count);
            // 子が無いときに最後の Spacing を引かないのは、Unity でもこの組だけ。
            total = child_count == 0 ? rule.padding
                                     : SumAxis(rule, static_cast<float>(DivideRoundUp(child_count, columns)));
        }
        return {.min = total, .preferred = total};
    }

    GridCells ComputeGridCells(const GridLayoutGroup& grid, uint32_t child_count, Vector2 size) noexcept
    {
        GridCells cells;
        if (child_count == 0)
        {
            return cells;
        }
        cells.child_count = child_count;

        const GridAxisRule horizontal = MakeAxisRule(grid, 0);
        const GridAxisRule vertical = MakeAxisRule(grid, 1);
        const uint32_t constraint_count = GetConstraintCount(grid);
        const bool is_column_fixed = grid.constraint == GridConstraint::FixedColumnCount;
        const bool is_row_fixed = grid.constraint == GridConstraint::FixedRowCount;
        uint32_t column_limit = 0;
        uint32_t row_limit = 0;
        if (is_column_fixed)
        {
            column_limit = constraint_count;
            row_limit = DivideRoundUp(child_count, constraint_count);
        }
        else if (is_row_fixed)
        {
            column_limit = DivideRoundUp(child_count, constraint_count);
            row_limit = constraint_count;
        }
        else
        {
            const auto count_axis = [child_count](const GridAxisRule& rule, float length) {
                return rule.cell + rule.spacing <= 0.0f ? child_count : CountFitting(rule, length, child_count);
            };
            column_limit = count_axis(horizontal, size.x);
            row_limit = count_axis(vertical, size.y);
        }

        // 候補はどれも 1 以上。
        if (grid.start_axis == GridAxis::Vertical)
        {
            cells.per_main_axis = row_limit;
            cells.rows = std::min(row_limit, child_count);
            cells.columns =
                std::min(column_limit, is_column_fixed ? child_count : DivideRoundUp(child_count, row_limit));
            cells.moved_count = is_column_fixed ? CountMoved(child_count, constraint_count, row_limit) : 0;
        }
        else
        {
            cells.per_main_axis = column_limit;
            cells.columns = std::min(column_limit, child_count);
            cells.rows = std::min(row_limit, is_row_fixed ? child_count : DivideRoundUp(child_count, column_limit));
            cells.moved_count = is_row_fixed ? CountMoved(child_count, constraint_count, column_limit) : 0;
        }

        const auto get_start = [&grid](const GridAxisRule& rule, uint32_t count, float length, int32_t axis) {
            const float cells_size =
                static_cast<float>(count) * rule.cell + static_cast<float>(count - 1) * rule.spacing;
            return rule.padding_begin +
                   (Finite(length) - rule.padding - cells_size) * GetAlignment(grid.child_alignment, axis);
        };
        cells.start = {get_start(horizontal, cells.columns, size.x, 0), get_start(vertical, cells.rows, size.y, 1)};
        return cells;
    }

    Vector2 GetGridCellOffset(const GridLayoutGroup& grid, const GridCells& cells, uint32_t index) noexcept
    {
        const bool is_vertical = grid.start_axis == GridAxis::Vertical;
        uint32_t main = index % cells.per_main_axis;
        uint32_t line = index / cells.per_main_axis;
        const uint32_t from_end = cells.child_count - index;
        if (from_end <= cells.moved_count)
        {
            // 置き直すのは子が Constraint の数より多いときだけなので、行（Vertical なら列）の数が Constraint の数。
            main = 0;
            line = (is_vertical ? cells.columns : cells.rows) - from_end;
        }

        // 範囲の外の列か行に置かれる子もあるので、反転は float で引く。
        float x = static_cast<float>(is_vertical ? line : main);
        float y = static_cast<float>(is_vertical ? main : line);
        if (grid.start_corner == GridCorner::UpperRight || grid.start_corner == GridCorner::LowerRight)
        {
            x = static_cast<float>(cells.columns - 1) - x;
        }
        if (grid.start_corner == GridCorner::LowerLeft || grid.start_corner == GridCorner::LowerRight)
        {
            y = static_cast<float>(cells.rows - 1) - y;
        }
        const GridAxisRule horizontal = MakeAxisRule(grid, 0);
        const GridAxisRule vertical = MakeAxisRule(grid, 1);
        return {cells.start.x + (horizontal.cell + horizontal.spacing) * x,
                cells.start.y + (vertical.cell + vertical.spacing) * y};
    }
}
