#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "Asset/Font/TextLayout.h"
#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::RenderPipeline
{
    // 値は、Scene の Image の列挙と同じ。描画のライブラリは Scene を読まないので、ここに同じ形を置く。
    enum class UiImageType : uint32_t
    {
        Simple = 0,
        Sliced = 1,
        Filled = 3,
    };

    enum class UiFillMethod : uint32_t
    {
        Horizontal = 0,
        Vertical = 1,
        Radial360 = 4,
    };

    enum class UiFillOrigin : uint32_t
    {
        Bottom = 0,
        Right = 1,
        Top = 2,
        Left = 3,
    };

    // UI の単位の点 p を、描く大きさの px にする。px = p.x * x_axis + p.y * y_axis + origin。
    struct UiPixelTransform
    {
        Float2 x_axis{1.0f, 0.0f};
        Float2 y_axis{0.0f, 1.0f};
        Float2 origin;
    };

    // 項目を切り取る、軸に平行な四角。描く大きさの px（左上が原点、Y が下）。to_pixel は掛けない。
    // max が min 以下なら、全部が切り取られる。
    struct UiClip
    {
        bool enabled = false;
        Float2 min;
        Float2 max;
    };

    // Image 1 つの描画の入力。
    struct UiImageItem
    {
        // pivot を原点とした四角。UI の単位で、Y は上向き。
        Float2 rect_min;
        Float2 rect_size;
        // 描く大きさの px へ。px は左上が原点で、Y は下向き。
        UiPixelTransform to_pixel;
        // リニア。画像の色に掛ける。
        Float4 color{1.0f, 1.0f, 1.0f, 1.0f};
        // 空なら、色だけで塗る。
        AssetRef texture;
        UiImageType type = UiImageType::Simple;
        bool preserve_aspect = false;
        // 左、下、右、上の順。単位は画像の px。
        Float4 border;
        UiFillMethod fill_method = UiFillMethod::Radial360;
        UiFillOrigin fill_origin = UiFillOrigin::Bottom;
        float fill_amount = 1.0f;
        bool fill_clockwise = true;
        UiClip clip;
    };

    // Text 1 つの描画の入力。
    struct UiTextItem
    {
        // pivot を原点とした四角の左下。UI の単位で、Y は上向き。字の位置に足す。
        Float2 rect_min;
        UiPixelTransform to_pixel;
        // リニア。
        Float4 color{1.0f, 1.0f, 1.0f, 1.0f};
        // 字の並び。値が変わらないあいだは、同じものを指す。
        std::shared_ptr<const Asset::TextLayoutResult> layout;
        UiClip clip;
    };

    enum class UiDrawKind : uint32_t
    {
        Image,
        Text,
    };

    // images か texts の 1 つを指す。
    struct UiDrawItem
    {
        UiDrawKind kind = UiDrawKind::Image;
        uint32_t index = 0;
        [[nodiscard]] bool operator==(const UiDrawItem&) const = default;
    };

    // 1 つのビューに重ねる UI。持ち主は呼ぶ側で、グラフの実行の終わりまで変えない。
    struct UiDrawList
    {
        // 並びの順は決めない。描く順は、order だけで決まる。
        std::vector<UiImageItem> images;
        std::vector<UiTextItem> texts;
        // 描く順（奥から手前）。images と texts は、ここから指されたものだけを描く。
        std::vector<UiDrawItem> order;

        [[nodiscard]] bool IsEmpty() const noexcept
        {
            return this->order.empty();
        }

        // 容量は残す（毎フレーム作り直しても、ヒープを確保しないため）。
        void Clear() noexcept
        {
            this->images.clear();
            this->texts.clear();
            this->order.clear();
        }
    };
}
