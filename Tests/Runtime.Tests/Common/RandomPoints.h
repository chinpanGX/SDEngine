#pragma once

#include <random>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Tests
{
    // 1 辺が half_width の 2 倍の立方体の中の点。<random> の分布を使わないのは、処理系で値が変わるため。
    [[nodiscard]] inline Vector3 MakeRandomPoint(std::mt19937& random, double half_width)
    {
        const auto next = [&random, half_width]() {
            return static_cast<float>((static_cast<double>(random()) * 0x1p-32 * 2.0 - 1.0) * half_width);
        };
        // 波かっこの初期化は、左から順に評価する。
        return {next(), next(), next()};
    }
}
