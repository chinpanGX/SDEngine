#pragma once

#include <array>
#include <cstdint>

#include "RenderHardwareInterface/Format.h"

namespace SDEngine::RenderPipeline
{
    // sRGB の 8 bit の色（RGBA）。テーマとは別に、ランタイム側の定数をここ 1 か所に持つ（FR-SV-02。D-EDT-18）。
    struct OverlayColor8
    {
        uint8_t r = 0;
        uint8_t g = 0;
        uint8_t b = 0;
        uint8_t a = 255;
    };

    // 選択アウトラインの色。sRGB (255, 102, 0)、不透明（Unity の Scene View の選択のオレンジに近い色。D-EDT-18）。
    inline constexpr OverlayColor8 SELECTION_OUTLINE_COLOR = {255, 102, 0, 255};
    // グリッドの線の色（アルファは線の濃さの上限。遠くで薄くする分は、描くときに掛ける）。
    inline constexpr OverlayColor8 GRID_COLOR = {128, 128, 128, 255};
    // ライト、カメラ、Volume のアイコンの色。
    inline constexpr OverlayColor8 ICON_COLOR = {230, 230, 230, 255};

    // 描く先の形式に合わせた、シェーダへ渡す色（0〜1）。オーバーレイはポストプロセスのあとの、表示用の値（sRGB）を
    // 描く。形式が UNORM（値をそのまま書く）なら sRGB の値を 255 で割ったもの。_SRGB（書くときに線形から sRGB
    // へ変換する） なら、sRGB を線形にしたもの。アルファは、どちらもそのまま。
    [[nodiscard]] std::array<float, 4> ToTargetColor(const OverlayColor8& color,
                                                     RenderHardwareInterface::Format target_format) noexcept;
}
