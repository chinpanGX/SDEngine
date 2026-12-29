#include "pch.h"
#include "Scene/UI/GridLayoutMath.h"

#include <algorithm>
#include <cmath>

namespace SDEngine::Scene
{
    namespace
    {
        // 割り切れる長さが、float の誤差で 1 つ少なく数えられないようにする余裕。Unity で、ちょうど入る幅から
        // 0.0005 狭いと入り、0.002 狭いと入らないことを測った。そのあいだの値。
        constexpr float COUNT_TOLERANCE = 0.001f;

        float Finite(float value) noexcept
        {
            return std::isfinite(value) ? value : 0.0f;
        }

        // 列（X）か行（Y）の、1 つの向きの並び。有限でない値は、もう 0 にしてある。
        struct Track
        {
            // 左か上の Padding。
            float lead = 0.0f;
            // 両側の Padding の和。
            float padding = 0.0f;
            float cell = 0.0f;
            float gap = 0.0f;
            // 隣の Cell までの距離。
            float pitch = 0.0f;
        };

        Track MakeTrack(const GridLayoutGroup& grid, int32_t axis) noexcept
        {
            Track track;
            if (axis == 0)
            {
                track.lead = static_cast<float>(grid.padding_left);
                track.padding = track.lead + static_cast<float>(grid.padding_right);
                track.cell = Finite(grid.cell_size.x);
                track.gap = Finite(grid.spacing.x);
            }
            else
            {
                track.lead = static_cast<float>(grid.padding_top);
                track.padding = track.lead + static_cast<float>(grid.padding_bottom);
                track.cell = Finite(grid.cell_size.y);
                track.gap = Finite(grid.spacing.y);
            }
            track.pitch = track.cell + track.gap;
            return track;
        }

        // count 個を並べた長さ。Padding を含む。間隔は count - 1 個なので、1 つ引く。
        float Extent(const Track& track, float count) noexcept
        {
            return track.padding + track.pitch * count - track.gap;
        }

        uint32_t FixedCount(const GridLayoutGroup& grid) noexcept
        {
            return static_cast<uint32_t>(std::max(grid.constraint_count, 1));
        }

        uint32_t LinesNeeded(uint32_t child_count, uint32_t per_line) noexcept
        {
            return child_count / per_line + (child_count % per_line != 0 ? 1 : 0);
        }

        // 合計に使う、Fixed でない側の数。合計は float で持つので、float で数える。子が無いと 0 になる。
        float LinesNeededForTotal(uint32_t child_count, uint32_t fixed_count) noexcept
        {
            return std::ceil(static_cast<float>(child_count) / static_cast<float>(fixed_count) - COUNT_TOLERANCE);
        }

        // length に入る Cell の数。1 から child_count まで。最後の Cell の後ろには間隔が要らないので、1
        // つ分を足して割る。
        uint32_t CountFitting(const Track& track, float length, uint32_t child_count) noexcept
        {
            const float room = Finite(length) - track.padding + track.gap + COUNT_TOLERANCE;
            const float count = std::floor(room / track.pitch);
            // 商は uint32_t の範囲を超えることがあるので、変換の前に切る。NaN も 1 にする。
            if (!(count > 1.0f))
            {
                return 1;
            }
            return count < static_cast<float>(child_count) ? static_cast<uint32_t>(count) : std::max(child_count, 1u);
        }

        // Fixed の数だけ行（Vertical なら列）を作るために、後ろから 1 つずつの行へ分ける子の数。前の子は per_line
        // ずつ詰め、分けた子は最後の行から順に置く。規則は、Unity で測った配置を、足りない行の数、1 行の数、
        // 子を 1 行の数で割った余りごとにまとめた表から求めた。
        uint32_t CountSplitChildren(uint32_t child_count, uint32_t fixed_count, uint32_t per_line) noexcept
        {
            const uint32_t packed_lines = LinesNeeded(child_count, per_line);
            if (child_count <= fixed_count || packed_lines >= fixed_count)
            {
                return 0;
            }
            const uint32_t missing_lines = fixed_count - packed_lines;
            // 余りが 0 の組: 1 つ分けると 1 行増える。per_line 個を分けると、詰めた行が 1 つ空いて、増えた分が 1
            // つ減る。 そのため、per_line - 1 行を増やすごとに、1 つ余分に分ける。 ここに来るのは per_line が 2
            // 以上のときだけなので、0 では割らない。
            uint32_t split = missing_lines + missing_lines / (per_line - 1);
            // 余りが 1 の組: 余りが 0 の組より 1 つ多い。最後の行に 1 つだけある子は、分けても行が増えない。
            if (child_count % per_line == 1)
            {
                ++split;
            }
            // 余りが 2 以上の組: 分ける数は、余りが 0
            // の組と同じ。それで行が足りない組では、分けた子の手前に空の行が残る。 例: 子が 34、Fixed が 11、1 行に 4
            // つのとき、8 行を詰め、1 行を空けて、最後の 2 つを 1 つずつ置く。
            return split;
        }

        // 格子の端。Child Alignment で、Padding の内側の余りを分ける。
        float AlignTrack(const Track& track, uint32_t count, float length, float alignment) noexcept
        {
            const float used = static_cast<float>(count) * track.cell + static_cast<float>(count - 1) * track.gap;
            return track.lead + (Finite(length) - track.padding - used) * alignment;
        }

        bool StartsAtRight(GridCorner corner) noexcept
        {
            return corner == GridCorner::UpperRight || corner == GridCorner::LowerRight;
        }

        bool StartsAtBottom(GridCorner corner) noexcept
        {
            return corner == GridCorner::LowerLeft || corner == GridCorner::LowerRight;
        }
    }

    UiAxisSizes SumGridWidth(const GridLayoutGroup& grid, uint32_t child_count) noexcept
    {
        // 列の数が決まらないときは、最小を 1 列、望ましい形を正方形に近い列の数にする。
        float min_columns = 1.0f;
        float preferred_columns = std::ceil(std::sqrt(static_cast<float>(child_count)));
        if (grid.constraint == GridConstraint::FixedColumnCount)
        {
            min_columns = static_cast<float>(FixedCount(grid));
            preferred_columns = min_columns;
        }
        else if (grid.constraint == GridConstraint::FixedRowCount)
        {
            min_columns = LinesNeededForTotal(child_count, FixedCount(grid));
            preferred_columns = min_columns;
        }
        const Track columns = MakeTrack(grid, 0);
        UiAxisSizes total;
        total.min = Extent(columns, min_columns);
        // 最小より小さくてもそのまま返す。Unity は、子が無い Flexible の Grid で、最小より小さい値を返す。
        total.preferred = Extent(columns, preferred_columns);
        return total;
    }

    UiAxisSizes SumGridHeight(const GridLayoutGroup& grid, uint32_t child_count, float width) noexcept
    {
        const Track rows = MakeTrack(grid, 1);
        float height = 0.0f;
        if (grid.constraint == GridConstraint::FixedColumnCount)
        {
            height = Extent(rows, LinesNeededForTotal(child_count, FixedCount(grid)));
        }
        else if (grid.constraint == GridConstraint::FixedRowCount)
        {
            height = Extent(rows, static_cast<float>(FixedCount(grid)));
        }
        else if (child_count == 0)
        {
            // この組だけは、子が無いときに間隔を引かない。Unity で測った高さが、Padding だけになるため。
            height = rows.padding;
        }
        else
        {
            // 決まった幅に入る列の数から、行の数を出す。格子の計算と違い、Cell と間隔の和が 0 以下なら 1 列とみなす。
            const Track columns = MakeTrack(grid, 0);
            const uint32_t column_count = columns.pitch <= 0.0f ? 1 : CountFitting(columns, width, child_count);
            height = Extent(rows, static_cast<float>(LinesNeeded(child_count, column_count)));
        }
        return {.min = height, .preferred = height};
    }

    GridCells ComputeGridCells(const GridLayoutGroup& grid, uint32_t child_count, Vector2 size) noexcept
    {
        GridCells cells;
        if (child_count == 0)
        {
            return cells;
        }
        cells.child_count = child_count;

        const Track column_track = MakeTrack(grid, 0);
        const Track row_track = MakeTrack(grid, 1);

        // 列と行の上限。Fixed は、決めた側がその数、反対の側が子を入れ切る数。Flexible は、四角に入る数。
        uint32_t column_capacity = 0;
        uint32_t row_capacity = 0;
        const uint32_t fixed_count = FixedCount(grid);
        if (grid.constraint == GridConstraint::FixedColumnCount)
        {
            column_capacity = fixed_count;
            row_capacity = LinesNeeded(child_count, fixed_count);
        }
        else if (grid.constraint == GridConstraint::FixedRowCount)
        {
            column_capacity = LinesNeeded(child_count, fixed_count);
            row_capacity = fixed_count;
        }
        else
        {
            // Cell と間隔の和が 0 以下だと、いくつでも入る。
            column_capacity =
                column_track.pitch <= 0.0f ? child_count : CountFitting(column_track, size.x, child_count);
            row_capacity = row_track.pitch <= 0.0f ? child_count : CountFitting(row_track, size.y, child_count);
        }

        // 並べる向き（main）に続けて置き、いっぱいになったら、次の行（Vertical なら列）へ移る。どの上限も 1 以上。
        const bool is_vertical = grid.start_axis == GridAxis::Vertical;
        const uint32_t main_capacity = is_vertical ? row_capacity : column_capacity;
        const uint32_t line_capacity = is_vertical ? column_capacity : row_capacity;
        // 行（Vertical なら列）の数が Fixed のときは、子が少なくても、その数を守る。
        const bool is_line_count_fixed =
            grid.constraint == (is_vertical ? GridConstraint::FixedColumnCount : GridConstraint::FixedRowCount);
        const uint32_t main_count = std::min(main_capacity, child_count);
        const uint32_t line_count =
            std::min(line_capacity, is_line_count_fixed ? child_count : LinesNeeded(child_count, main_capacity));

        cells.per_main_axis = main_capacity;
        cells.columns = is_vertical ? line_count : main_count;
        cells.rows = is_vertical ? main_count : line_count;
        cells.moved_count = is_line_count_fixed ? CountSplitChildren(child_count, fixed_count, main_capacity) : 0;
        cells.start = {AlignTrack(column_track, cells.columns, size.x, GetAlignment(grid.child_alignment, 0)),
                       AlignTrack(row_track, cells.rows, size.y, GetAlignment(grid.child_alignment, 1))};
        return cells;
    }

    Vector2 GetGridCellOffset(const GridLayoutGroup& grid, const GridCells& cells, uint32_t index) noexcept
    {
        const bool is_vertical = grid.start_axis == GridAxis::Vertical;
        const uint32_t line_count = is_vertical ? cells.columns : cells.rows;
        // 分けた子は、後ろから順に、最後の行（Vertical なら列）から 1 つずつの先頭に置く。
        const uint32_t from_end = cells.child_count - index;
        const bool is_split = from_end <= cells.moved_count;
        const uint32_t main = is_split ? 0 : index % cells.per_main_axis;
        const uint32_t line = is_split ? line_count - from_end : index / cells.per_main_axis;

        // 範囲の外の列か行に置かれる子もあるので、反転は float で引く。
        float column = static_cast<float>(is_vertical ? line : main);
        float row = static_cast<float>(is_vertical ? main : line);
        if (StartsAtRight(grid.start_corner))
        {
            column = static_cast<float>(cells.columns - 1) - column;
        }
        if (StartsAtBottom(grid.start_corner))
        {
            row = static_cast<float>(cells.rows - 1) - row;
        }
        return {cells.start.x + MakeTrack(grid, 0).pitch * column, cells.start.y + MakeTrack(grid, 1).pitch * row};
    }
}
