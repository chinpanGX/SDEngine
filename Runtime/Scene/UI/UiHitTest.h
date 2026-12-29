#pragma once

#include <optional>

#include "Core/Guid.h"
#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"
#include "Scene/Entity.h"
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

    // 画面の px を、要素の局所座標にする。倍率が 0 以下か有限でないときと、行列がつぶれているときは空。
    [[nodiscard]] std::optional<Vector2> ScreenToLocal(const UiLayoutResult& layout, Vector2 screen_point,
                                                       UiScreenSize screen) noexcept;

    // 上の 3 つの逆。要素の局所座標から、入力の座標（窓のクライアントの px）までを順に直す。
    [[nodiscard]] Vector2 LocalToCanvas(const UiLayoutResult& layout, Vector2 local) noexcept;
    [[nodiscard]] Vector2 CanvasToScreen(Vector2 canvas_point, UiScreenSize screen, float scale_factor) noexcept;
    // rect の幅か高さが 0 以下なら、画面の px をそのまま返す（InputToScreen と同じ扱い）。
    [[nodiscard]] Float2 ScreenToInput(Vector2 screen_point, const UiInputRect& rect, UiScreenSize screen) noexcept;

    // 画面の px では、上と左の辺を含み、下と右の辺を含まない（隣り合う四角の境で、どちらか 1 つだけに当てるため）。
    // 大きさが 0 以下の四角では偽。
    [[nodiscard]] bool Contains(const UiRect& rect, Vector2 local) noexcept;

    // 点が、要素の切り取る四角の中にあるか。canvas_point は Canvas の点（左下が原点、UI の単位）。
    // has_clip が偽なら真。大きさ 0 の四角では、どの点も偽。
    [[nodiscard]] bool IsInsideClip(const UiLayoutResult& layout, Vector2 canvas_point) noexcept;

    // 点が、先祖の有効な Rect Mask 2D の、枠そのものの全部の中にあるか。1 つも無ければ真。
    // 回転した枠では、切り取る四角が枠の外にはみ出す。そこは見えていても押せないので、枠の形で比べる。
    [[nodiscard]] bool IsInsideRectMasks(Scene& scene, Entity entity, Vector2 canvas_point);

    // 一番手前の Raycast Target。切り取られた所と、Rect Mask 2D
    // の枠の外では当たらない。無いときと、画面の外の点では、空の Guid。
    [[nodiscard]] Guid FindTopRaycastTarget(Scene& scene, Vector2 screen_point);
}
