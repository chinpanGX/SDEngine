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

    // UiLayoutSystem が求めた UI の配置（ランタイム専用。保存しない、エディタに送らない）。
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
    };
}
