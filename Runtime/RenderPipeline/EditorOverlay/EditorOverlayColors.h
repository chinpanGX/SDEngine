#pragma once

#include <array>
#include <cstdint>

#include "RenderHardwareInterface/Format.h"

namespace SDEngine::RenderPipeline
{
    // sRGB の 8 bit の色（RGBA）。テーマとは別に、ランタイム側の定数をここ 1 か所に持つ。
    struct OverlayColor8
    {
        uint8_t r = 0;
        uint8_t g = 0;
        uint8_t b = 0;
        uint8_t a = 255;
    };

    // 選択アウトラインの色。sRGB (255, 102, 0)、不透明（Unity の Scene View の選択のオレンジに近い色）。
    inline constexpr OverlayColor8 SELECTION_OUTLINE_COLOR = {255, 102, 0, 255};
    // グリッドの線の色（アルファは線の濃さの上限。遠くで薄くする分は、描くときに掛ける）。
    inline constexpr OverlayColor8 GRID_COLOR = {128, 128, 128, 255};
    // ライト、カメラ、Volume のアイコンの色。
    inline constexpr OverlayColor8 ICON_COLOR = {230, 230, 230, 255};
    // Scene View の UI。根の Canvas の板の枠は、選択の枠より目立たせない。
    inline constexpr OverlayColor8 UI_CANVAS_OUTLINE_COLOR = {230, 230, 230, 255};
    // UI の色によらず、枠の上で見える色。
    inline constexpr OverlayColor8 UI_HANDLE_COLOR = {255, 255, 255, 255};
    // つまみと、形と色で見分ける。
    inline constexpr OverlayColor8 UI_ANCHOR_COLOR = {77, 166, 255, 255};
    // Volume のギズモの色。sRGB (51, 204, 26)（Unity の Volume のギズモの既定色 (0.2, 0.8, 0.1) と同じ）。
    // アルファは、描くときに下の不透明度を掛ける。
    inline constexpr OverlayColor8 VOLUME_GIZMO_COLOR = {51, 204, 26, 255};
    // Volume のギズモの不透明度。選んでいないものは、形状の実線 0.5、ブレンド距離の範囲の破線 0.25。選んだものは、実線
    // 1.0、破線 0.5 にして、形状の面を 0.1 で塗る。
    inline constexpr float VOLUME_GIZMO_SHAPE_ALPHA = 0.5f;
    inline constexpr float VOLUME_GIZMO_BLEND_ALPHA = 0.25f;
    inline constexpr float VOLUME_GIZMO_SELECTED_SHAPE_ALPHA = 1.0f;
    inline constexpr float VOLUME_GIZMO_SELECTED_BLEND_ALPHA = 0.5f;
    inline constexpr float VOLUME_GIZMO_SELECTED_FILL_ALPHA = 0.1f;
    // Collider の線の色。sRGB (145, 244, 139)（Unity の Collider の線の色と同じ）。Volume のギズモより明るい緑。
    // アルファは、描くときに下の不透明度を掛ける。
    inline constexpr OverlayColor8 COLLIDER_LINE_COLOR = {145, 244, 139, 255};
    // 見える線の不透明度（Unity の同じ色の A）。
    inline constexpr float COLLIDER_LINE_ALPHA = 210.0f / 255.0f;
    // シーンの物の裏に隠れる線は、見える線の不透明度にこの値を掛ける（Unity が裏を向く線に掛ける値と同じ）。
    inline constexpr float COLLIDER_HIDDEN_ALPHA_SCALE = 0.2f;
    // 音の範囲の線の色。sRGB (128, 179, 255)（Unity の Audio Source の球の色と同じ）。Min と Max で同じ色。
    inline constexpr OverlayColor8 AUDIO_RANGE_COLOR = {128, 179, 255, 255};
    // 見える線の不透明度。隠れる線には、Collider の線と同じ倍率を掛ける。
    inline constexpr float AUDIO_RANGE_ALPHA = 0.5f;
    // 粒の出る形の線の色。sRGB (157, 208, 222)（Unity の Scene View で測った、Particle System の形の線の画素の値）。
    inline constexpr OverlayColor8 PARTICLE_SHAPE_COLOR = {157, 208, 222, 255};
    // 見える線の不透明度。隠れる線には、Collider の線と同じ倍率を掛ける。
    inline constexpr float PARTICLE_SHAPE_ALPHA = 1.0f;

    // 描く先の形式に合わせた、シェーダへ渡す色（0〜1）。オーバーレイはポストプロセスのあとの、表示用の値（sRGB）を
    // 描く。形式が UNORM（値をそのまま書く）なら sRGB の値を 255 で割ったもの。_SRGB（書くときに線形から sRGB
    // へ変換する） なら、sRGB を線形にしたもの。アルファは、どちらもそのまま。
    [[nodiscard]] std::array<float, 4> ToTargetColor(const OverlayColor8& color,
                                                     RenderHardwareInterface::Format target_format) noexcept;
}
