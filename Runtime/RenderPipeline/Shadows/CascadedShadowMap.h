#pragma once

#include <array>
#include <cstdint>

#include "Core/Math.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/Shadows/ShadowSettings.h"

namespace SDEngine::RenderPipeline
{
    // 分割の範囲を決める値。
    struct CascadeSplitDesc
    {
        float near_plane = 0.1f;
        float max_distance = 150.0f;
        uint32_t cascade_count = 4;
        // 対数と均等の混ぜ方（0 が均等、1 が対数）。
        float lambda = 0.5f;
    };

    // 分割の境目（カメラからの奥行き）。[0] が near、[cascade_count] が max_distance。使わない後ろは max_distance。
    using CascadeSplits = std::array<float, MAX_SHADOW_CASCADES + 1>;

    // 対数と均等の分割を lambda で混ぜた境目を求める（D-RND-05）。
    [[nodiscard]] CascadeSplits ComputeCascadeSplits(const CascadeSplitDesc& desc);

    // 1 つの分割の正射影を決める値。
    struct CascadeProjectionDesc
    {
        Float3 camera_position;
        // カメラの回転（クォータニオン）。
        Float4 camera_rotation = {0, 0, 0, 1};
        // 縦の画角（ラジアン）と、幅 / 高さ。
        float fov_y = 1.0471976f;
        float aspect = 16.0f / 9.0f;
        // 分割の範囲（カメラからの奥行き）。
        float slice_near = 0.1f;
        float slice_far = 10.0f;
        // 面から光源へ向かう単位ベクトル。
        Float3 to_light = {0, 1, 0};
        // シャドウマップの 1 辺。
        uint32_t resolution = 2048;
        // 範囲より光に近い側に、影を落とす物を入れるための余白（m）。
        float caster_extension = 150.0f;
    };

    // 分割 1 つ分の、ライトの正射影（Reverse-Z）。
    struct CascadeProjection
    {
        // ワールドからライトのビューへ。原点はテクセルの格子にスナップしてある。
        Matrix4x4 view;
        Matrix4x4 view_projection;
        // スナップした原点（ライトのビューの x, y。ライトの向きを基準にした座標）を、ワールドの格子に置いたもの。
        // origin / texel_size が整数になる。
        Float2 snapped_origin;
        // シャドウマップの 1 テクセルのワールドでの大きさ（m）。
        float texel_size = 0.0f;
        // 分割の視錐台を囲む球の半径（m）。
        float radius = 0.0f;
    };

    // 分割の視錐台を囲む球で正射影の大きさを決め、射影の原点をテクセルの単位にスナップする（カメラが動いても影が揺れない。
    // D-RND-05）。GPU を使わない。
    [[nodiscard]] CascadeProjection ComputeCascadeProjection(const CascadeProjectionDesc& desc);

    // Directional の CSM 全体。
    struct CascadedShadowSetup
    {
        uint32_t cascade_count = 0;
        CascadeSplits splits = {};
        std::array<CascadeProjection, MAX_SHADOW_CASCADES> cascades = {};
    };

    // camera から見た Directional（to_light）の CSM を求める。aspect は幅 / 高さ。
    [[nodiscard]] CascadedShadowSetup ComputeCascadedShadowSetup(const Camera& camera, float aspect,
                                                                 const Float3& to_light,
                                                                 const ShadowSettings& settings);
}
