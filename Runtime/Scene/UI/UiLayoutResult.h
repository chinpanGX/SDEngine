#pragma once

#include <cstdint>

#include <DirectXMath.h>

#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // pivot を原点にした四角。min は左下。
    struct UiRect
    {
        Vector2 min;
        Vector2 size;
    };

    // 部品が決めた値の印。決めるのは、並べる部品（親の Layout Group、自分の Content Size Fitter）と、
    // Slider と Scrollbar。番号がエディタと同じなのは、Height まで。
    enum class UiDrivenFlags : uint32_t
    {
        None = 0,
        PositionX = 1,
        PositionY = 2,
        Width = 4,
        Height = 8,
        // Slider や Scrollbar が、アンカーを毎フレーム決めている。Scene View のつまみだけが使い、エディタには送らない。
        Anchors = 16,
    };

    constexpr UiDrivenFlags operator|(UiDrivenFlags left, UiDrivenFlags right) noexcept
    {
        return static_cast<UiDrivenFlags>(static_cast<uint32_t>(left) | static_cast<uint32_t>(right));
    }

    constexpr UiDrivenFlags& operator|=(UiDrivenFlags& left, UiDrivenFlags right) noexcept
    {
        left = left | right;
        return left;
    }

    constexpr bool HasAny(UiDrivenFlags value, UiDrivenFlags mask) noexcept
    {
        return (static_cast<uint32_t>(value) & static_cast<uint32_t>(mask)) != 0;
    }

    // UiLayoutSystem が求めた UI の配置（ランタイム専用。保存しない）。
    // エディタには、選んだ要素の driven の値だけを送る。
    // 非アクティブで描かない要素にも付く（Scene View と Inspector が四角を使うため）。
    struct UiLayoutResult
    {
        static constexpr bool DIGEST_UNTRACKED = true;

        // 単位は UI の単位。
        UiRect rect;
        // pivot が原点の空間から、画面の左下が原点の Canvas の空間へ。単位は UI の単位。
        DirectX::XMFLOAT4X4 world{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                  0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
        // 属する根の Canvas。
        Guid canvas;
        // UI の単位に掛けると px になる。
        float scale_factor = 1.0f;
        // シーン全体で 1 つの番号。大きいほど手前。
        uint32_t draw_order = 0;
        // 偽なら描かない。親のどれかが非アクティブか、Canvas が無効。
        bool visible = true;
        // 先祖の Rect Mask 2D が、自分を切り取る。自分に付いた Rect Mask 2D は入らない。
        bool has_clip = false;
        // 切り取る四角。根の Canvas の面の X と Y（左下が原点、UI の単位）。min は左下。
        // 大きさが 0 なら、全部が切り取られる。has_clip が偽なら使わない。
        UiRect clip;
        // 値が変わったかを見る番号。上の値のどれかが変わったときだけ、新しい番号になる。0 にはならない。
        uint64_t layout_id = 0;
        // UiLayoutSystem だけが使う。今回の計算で書いた印。
        bool visited = false;

        // ここから下は、エディタの Inspector とドラッグが使う。描画の入力ではないので、layout_id を変えない。
        UiDrivenFlags driven = UiDrivenFlags::None;
        // Rect Transform と同じ形の値。位置が決められる軸は、アンカーを親の左上としたときの値。
        // 部品が決めない軸は、保存した値。
        Vector2 driven_anchored_position;
        Vector2 driven_size_delta;
        // 親の rect.size。根の Canvas では 0。
        Vector2 parent_size;
        // 祖先のどれかの幅か高さを、部品が決めている。
        bool is_parent_size_driven = false;
    };
}
