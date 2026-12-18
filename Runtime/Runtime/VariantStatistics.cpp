#include "Runtime/VariantStatistics.h"

#include <algorithm>
#include <vector>

namespace SDEngine
{
    Result<double, std::string> Median(std::span<const double> values)
    {
        if (values.empty())
        {
            return std::unexpected("中央値を取る値が無い");
        }
        std::vector<double> sorted(values.begin(), values.end());
        std::ranges::sort(sorted);
        const size_t middle = sorted.size() / 2;
        return sorted.size() % 2 == 1 ? sorted[middle] : (sorted[middle - 1] + sorted[middle]) / 2.0;
    }

    Result<double, std::string> MedianRatio(std::span<const double> first, std::span<const double> second)
    {
        const auto first_median = Median(first);
        if (!first_median)
        {
            return std::unexpected(first_median.error());
        }
        const auto second_median = Median(second);
        if (!second_median)
        {
            return std::unexpected(second_median.error());
        }
        if (*first_median <= 0.0)
        {
            return std::unexpected("1 つ目の設定の中央値が 0 以下なので、比を取れない");
        }
        return *second_median / *first_median;
    }
}
