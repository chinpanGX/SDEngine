#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine
{
    // 格子の大きさ 1 の、なめらかで発散の無い乱数。粒が 1 か所に集まらない。
    // 同じ引数なら、いつも同じ値。1 つの軸の二乗平均の平方根は、octaves が 1 のとき約 1。
    // octaves は 1 以上。1 つ増えるごとに、細かさが 2 倍で、幅が半分のものを重ねる。
    // 有限でない位置と、絶対値が 2^24 以上の位置では 0。格子の番号が整数に収まらないため。
    [[nodiscard]] Vector3 EvaluateCurlNoise(const Vector3& position, uint32_t seed, int32_t octaves);
}
