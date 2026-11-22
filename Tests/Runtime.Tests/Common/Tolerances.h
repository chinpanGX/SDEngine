#pragma once

#include <string_view>

namespace SDEngine::Tests
{
    // Tests/tolerances.json の許容値を、名前で引く（FR-TST-05。D-TST-09）。
    // 値は、JSON の "unit" が "1/255" なら 255 分の 1 を単位にした数（8 ビットの画素値の差でそのまま比べられる）。
    // 名前が無いときは、テストの書き間違いなので std::out_of_range を投げる（doctest が失敗として報告する）。
    [[nodiscard]] double GetTolerance(std::string_view name);
}
