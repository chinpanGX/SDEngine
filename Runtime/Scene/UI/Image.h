#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 保存の値は、Unity の Image.Type に合わせる。2 は Tiled の番号なので、使わずに空ける。
    enum class ImageType : int32_t
    {
        Simple = 0,
        Sliced = 1,
        Filled = 3,
    };

    // 保存の値は、Unity の Image.FillMethod に合わせる。2 と 3 は Radial 90 と 180 の番号なので、空ける。
    enum class ImageFillMethod : int32_t
    {
        Horizontal = 0,
        Vertical = 1,
        Radial360 = 4,
    };

    // 塗り始める辺。横は Right だけが右から、縦は Top だけが上から。ほかは左から、下から。
    enum class ImageFillOrigin : int32_t
    {
        Bottom = 0,
        Right = 1,
        Top = 2,
        Left = 3,
    };

    // Rect Transform の四角に、画像か色を描く。
    struct Image
    {
        bool enabled = true;
        // 空なら、色だけで塗る。
        AssetRef sprite;
        // リニア。画像の色に掛ける。
        Color color{1.0f, 1.0f, 1.0f, 1.0f};
        // 入力の当たり判定に使うか。描画には使わない。
        bool raycast_target = true;
        ImageType type = ImageType::Simple;
        // 画像の縦横比を保って、四角の中に収める（Simple と Filled）。
        bool preserve_aspect = false;
        // Sliced の境界。単位は画像の px。
        float border_left = 0.0f;
        float border_bottom = 0.0f;
        float border_right = 0.0f;
        float border_top = 0.0f;
        ImageFillMethod fill_method = ImageFillMethod::Radial360;
        ImageFillOrigin fill_origin = ImageFillOrigin::Bottom;
        // 塗る割合。0 から 1。
        float fill_amount = 1.0f;
        bool fill_clockwise = true;
    };
}
