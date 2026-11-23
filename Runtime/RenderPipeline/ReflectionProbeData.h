#pragma once

#include "Core/Math.h"

namespace SDEngine::RenderPipeline
{
    // RenderScene に入れる Reflection Probe の描画用データ（FR-RND-05）。RenderPipeline は Scene を参照しない（D-ENG-52）。
    // 箱はワールドの軸に沿った箱（中心と全体の大きさ）。回転と拡大縮小は RenderExtractSystem が捨てて、大きさに掛ける。
    struct ReflectionProbeData
    {
        // 箱の中心（プローブの位置 + box_offset）。
        Float3 box_center = {0, 0, 0};
        // 箱の全体の大きさ（box_size × ワールドの拡大縮小の絶対値）。
        Float3 box_size = {10, 10, 10};
        // Box Projection を使うか。
        bool box_projection = false;
        // キャプチャする位置（プローブの位置）。
        Float3 capture_position = {0, 0, 0};
    };

    // 太陽（シーンで最も明るい Directional Light。FR-RND-05 の決めたこと 5）。
    struct RenderSun
    {
        // 面から光源への向き（正規化済み）。
        Float3 to_light = {0, 1, 0};
        Float3 color = {1, 1, 1};
        // 照度（lux）。
        float intensity = 0.0f;
    };
}
