#pragma once

// パニーニ投影の式。CPU（パスの定数とテスト）と HLSL で共有する。
// 出典: Sharpless、Postle、German 2010「Pannini: A New Projection for Rendering Wide Angle Perspective Images」の
// 投影の式。式から導いた（コードは写していない）。
//   半径 1 の円柱の上の点（方位角 phi、高さ h）を、円柱の軸から d だけ後ろの点から、軸の前 1 の平面へ写す。
//   倍率を S = (d + 1) / (d + cos(phi)) とすると、平面の上の位置は x = S * sin(phi)、y = S * h。
//   同じ点を透視投影（円柱の軸から、同じ平面へ）で写すと X = tan(phi)、Y = h / cos(phi)。
//   そのため、パニーニの位置から透視投影の位置へは、x と y に同じ値 1 / (S * cos(phi)) を掛ける。

#ifndef __HLSL_VERSION
#include <cmath>

#include "Shaders/HlslCompat.h"
#define PANINI_FN inline
#else
#define PANINI_FN
#endif

// パニーニの位置を透視投影の位置へ直す倍率。cos_phi は、その点の方位角の余弦。
PANINI_FN float PaniniToPerspectiveFactor(float cos_phi, float d)
{
    return (d + cos_phi) / ((d + 1.0f) * cos_phi);
}

// z = 1 の平面上の位置 view_pos を、距離 d のパニーニ投影で、元の画像の平面上の位置に戻す。d = 0 なら変えない。
PANINI_FN float2 PaniniProject(float2 view_pos, float d)
{
    // x = S * sin(phi) を cos(phi) について解く。k = x / (d + 1) と置くと k * (d + cos) = sin。
    // 両辺を 2 乗して sin^2 = 1 - cos^2 を入れると、(1 + k^2) cos^2 + 2 k^2 d cos + k^2 d^2 - 1 = 0。
    // 前を向く側（cos が大きい方）の解を取る。
    float k = view_pos.x / (d + 1.0f);
    float k_sq = k * k;
    float cos_phi = (sqrt(1.0f + k_sq * (1.0f - d * d)) - k_sq * d) / (1.0f + k_sq);
    float factor = PaniniToPerspectiveFactor(cos_phi, d);
    float2 result = {view_pos.x * factor, view_pos.y * factor};
    return result;
}

// 画面の端の位置（z = 1 の平面上）。fov_y は縦の画角（ラジアン）、aspect は幅 / 高さ。
PANINI_FN float2 PaniniViewExtents(float fov_y, float aspect)
{
    float half_height = tan(0.5f * fov_y);
    float2 extents = {aspect * half_height, half_height};
    return extents;
}

// 投影のあとに画面の外が見えないように縮める倍率。縦と横で同じ値になるので 1 つだけ返す。
PANINI_FN float PaniniCropScale(float2 extents, float d)
{
    // 元の画像の横の端（X = extents.x）がパニーニで写る位置を、出力の横の端に合わせる。
    // 端の方位角は tan(phi) = extents.x なので、cos(phi) = 1 / sqrt(1 + X^2)。倍率は、上の倍率の逆数。
    float cos_edge = 1.0f / sqrt(1.0f + extents.x * extents.x);
    return 1.0f / PaniniToPerspectiveFactor(cos_edge, d);
}

// 出力の uv が読む、元の画像の uv。scale ははみ出しを切る倍率（1 なら切らない）。
PANINI_FN float2 PaniniSourceUv(float2 uv, float2 extents, float scale, float d)
{
    float2 centered = {2.0f * uv.x - 1.0f, 2.0f * uv.y - 1.0f};
    float2 view_pos = {centered.x * extents.x * scale, centered.y * extents.y * scale};
    float2 projected = PaniniProject(view_pos, d);
    float2 source_uv = {0.5f + 0.5f * projected.x / extents.x, 0.5f + 0.5f * projected.y / extents.y};
    return source_uv;
}
