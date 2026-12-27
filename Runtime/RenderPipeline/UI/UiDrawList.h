#pragma once

#include <cstdint>
#include <vector>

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
    };

    // 1 つのビューに重ねる UI。持ち主は呼ぶ側で、グラフの実行の終わりまで変えない。
    struct UiDrawList
    {
        // 奥から手前の順。
        std::vector<UiImageItem> images;

        [[nodiscard]] bool IsEmpty() const noexcept
        {
            return this->images.empty();
        }

        // 容量は残す（毎フレーム作り直しても、ヒープを確保しないため）。
        void Clear() noexcept
        {
            this->images.clear();
        }
    };
}
