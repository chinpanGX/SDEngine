#pragma once

#include <span>
#include <string>

#include "Core/Result.h"

namespace SDEngine
{
    // 中央値。数が偶数なら、真ん中の 2 つの平均。1 回の測定は外れ値に引かれるので、くり返した測定の代表に使う。
    // 空の入力はエラー。
    [[nodiscard]] Result<double, std::string> Median(std::span<const double> values);

    // 2 つ目の設定の中央値を、1 つ目の設定の中央値で割った比。どちらかが空か、1 つ目の中央値が 0
    // 以下ならエラー。
    [[nodiscard]] Result<double, std::string> MedianRatio(std::span<const double> first,
                                                          std::span<const double> second);
}
