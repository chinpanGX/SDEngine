#pragma once

// パニーニ投影の式。CPU（パスの定数とテスト）と HLSL で共有する。
// 式は URP 17.7.0 の Shaders/PostProcessing/PaniniProjection.shader と Runtime/Passes/PostProcessPass.cs に合わせる。

#ifndef __HLSL_VERSION
#include <cmath>

#include "Shaders/HlslCompat.h"
#define PANINI_FN inline
#else
#define PANINI_FN
#endif

// z = 1 の平面上の位置 view_pos を、距離 d のパニーニ投影で、元の画像の平面上の位置に戻す。d = 0 なら変えない。
PANINI_FN float2 PaniniProject(float2 view_pos, float d)
{
    float view_dist = 1.0f + d;
    float hyp_sq = view_pos.x * view_pos.x + view_dist * view_dist;
    float isect_d = view_pos.x * d;
    float isect_discrim = hyp_sq - isect_d * isect_d;
    float cyl_dist_minus_d = (-isect_d * view_pos.x + view_dist * sqrt(isect_discrim)) / hyp_sq;
    float cyl_dist = cyl_dist_minus_d + d;
    float factor = (cyl_dist / view_dist) / cyl_dist_minus_d;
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
    float view_dist = 1.0f + d;
    float proj_hyp = sqrt(extents.x * extents.x + 1.0f);
    float cyl_dist_minus_d = 1.0f / proj_hyp;
    float cyl_dist = cyl_dist_minus_d + d;
    return cyl_dist_minus_d * (view_dist / cyl_dist);
}

// 出力の uv が読む、元の画像の uv。scale ははみ出しを切る倍率（1 なら切らない）。
PANINI_FN float2 PaniniSourceUv(float2 uv, float2 extents, float scale, float d)
{
    float2 view_pos = {(2.0f * uv.x - 1.0f) * extents.x * scale, (2.0f * uv.y - 1.0f) * extents.y * scale};
    float2 projected = PaniniProject(view_pos, d);
    float2 source_uv = {projected.x / extents.x * 0.5f + 0.5f, projected.y / extents.y * 0.5f + 0.5f};
    return source_uv;
}
