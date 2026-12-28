#pragma once

namespace SDEngine
{
    // 1 成分の変換（IEC 61966-2-1 の区分の式）。0 より小さい値も 1 より大きい値も、切らない。
    // 負の値は直線の側、1 より大きい値（HDR）はべき乗の側に入る。
    [[nodiscard]] float LinearToSrgb(float value) noexcept;
    [[nodiscard]] float SrgbToLinear(float value) noexcept;
}
