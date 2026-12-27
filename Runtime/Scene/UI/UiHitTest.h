#pragma once

#include <optional>

#include "Core/Guid.h"
#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"
#include "Scene/UI/UiInputRect.h"
#include "Scene/UI/UiLayoutResult.h"
#include "Scene/UI/UiScreenSize.h"

// 画面の点にある UI を探す計算。どれもヒープを確保しない。
namespace SDEngine::Scene
{
    class Scene;

    // 画面の px（左上が原点、Y が下）。絵の外（余白）の点も、端に寄せずにそのまま返す。
    [[nodiscard]] Vector2 InputToScreen(Float2 mouse, const UiInputRect& rect, UiScreenSize screen) noexcept;

    // Canvas の点（左下が原点、Y が上、UI の単位）。scale_factor は 0 より大きいこと。
    [[nodiscard]] Vector2 ScreenToCanvas(Vector2 screen_point, UiScreenSize screen, float scale_factor) noexcept;

    // 要素の局所座標（pivot が原点）。Canvas の点は UI の単位。行列がつぶれていれば空。
    [[nodiscard]] std::optional<Vector2> CanvasToLocal(const UiLayoutResult& layout, Vector2 canvas_point) noexcept;

    // 一番手前の Raycast Target。無いときと、画面の外の点では、空の Guid。
    [[nodiscard]] Guid FindTopRaycastTarget(Scene& scene, Vector2 screen_point);
}
