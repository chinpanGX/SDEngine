#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"
#include "Scene/UI/CanvasScaler.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/UiLayoutResult.h"
#include "Scene/UI/UiScreenSize.h"

namespace SDEngine::Scene
{
    // 軸ごとに同じ計算をするための読み書き。axis は 0 が X、1 が Y。
    [[nodiscard]] inline float& AxisOf(Vector2& value, int32_t axis) noexcept
    {
        return axis == 0 ? value.x : value.y;
    }

    [[nodiscard]] inline float AxisOf(const Vector2& value, int32_t axis) noexcept
    {
        return axis == 0 ? value.x : value.y;
    }

    struct UiRectPlacement
    {
        UiRect rect;
        // 親の pivot から見た、自分の pivot の位置。
        Vector2 position;
    };

    // 親の四角（親の pivot が原点）から、自分の四角と pivot の位置を求める。
    // アンカーの min が max より大きいときと、大きさが 0 か負になるときも、式のまま計算する。
    [[nodiscard]] UiRectPlacement ComputeUiRect(const UiRect& parent, const RectTransform& value) noexcept;

    // UI の単位に掛けると px になる倍率。scaler が nullptr か無効、Constant Pixel Size なら 1。
    // Reference Resolution が 0 以下か有限でないときと、画面の幅か高さが 0 のときも 1（0 で割らないため）。
    [[nodiscard]] float ComputeCanvasScale(const CanvasScaler* scaler, UiScreenSize screen) noexcept;
}
