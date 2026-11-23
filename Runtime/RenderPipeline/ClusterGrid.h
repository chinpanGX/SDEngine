#pragma once

#include <cstdint>

#include "Core/Math.h"

namespace SDEngine::RenderPipeline
{
    // クラスタードライトの格子（D-RND-05）。画面を 16 x 9 に等分し、奥行きを near と far のあいだで対数に 24 に分ける。
    // HLSL（Shaders/ClusterGrid.hlsli）と同じ式で、CPU の版はテストの参照に使う。
    constexpr uint32_t CLUSTER_COUNT_X = 16;
    constexpr uint32_t CLUSTER_COUNT_Y = 9;
    constexpr uint32_t CLUSTER_COUNT_Z = 24;
    constexpr uint32_t CLUSTER_COUNT = CLUSTER_COUNT_X * CLUSTER_COUNT_Y * CLUSTER_COUNT_Z;

    // 1 クラスタに載せるライトの上限。超えたライトは捨てて、数える（LightingStats）。値は、test_clustered_lights
    // の配置で 測った 1 クラスタの最大数より大きい 2 の冪にした。ClusterConstants
    // でシェーダへ渡すので、変えるのはここだけ。
    constexpr uint32_t MAX_LIGHTS_PER_CLUSTER = 128;
    // 1 フレームに詰められる Point と Spot の数（超えた分は無視する）。
    constexpr uint32_t MAX_PUNCTUAL_LIGHTS = 2048;

    // クラスタの出力のバッファ（生のバイトアドレスバッファ 1 本）の中の置き場所（バイト）。HLSL の同名の定数と同じ値。
    //   0: 上限を超えて捨てたライトの数（uint 1 つ。残りは詰め物）
    //   CLUSTER_COUNTS_OFFSET: クラスタごとのライトの数（uint x CLUSTER_COUNT）
    //   CLUSTER_INDICES_OFFSET: クラスタごとのライトの番号（uint x MAX_LIGHTS_PER_CLUSTER を CLUSTER_COUNT 個）
    constexpr uint64_t CLUSTER_DROPPED_OFFSET = 0;
    constexpr uint64_t CLUSTER_COUNTS_OFFSET = 256;
    constexpr uint64_t CLUSTER_INDICES_OFFSET = CLUSTER_COUNTS_OFFSET + uint64_t{CLUSTER_COUNT} * 4;
    constexpr uint64_t CLUSTER_BUFFER_SIZE =
        CLUSTER_INDICES_OFFSET + uint64_t{CLUSTER_COUNT} * MAX_LIGHTS_PER_CLUSTER * 4;

    // クラスタの格子を決める値。カメラから求める。
    struct ClusterGridDesc
    {
        float near_plane = 0.1f;
        float far_plane = 1000.0f;
        // 縦の画角の半分の tan。
        float tan_half_fov_y = 0.57735027f;
        // 幅 / 高さ。
        float aspect = 16.0f / 9.0f;
    };

    // ビュー空間（左手系、+Z が前）の、軸に平行な箱。
    struct ClusterBounds
    {
        Float3 min;
        Float3 max;
    };

    class ClusterGrid
    {
      public:
        explicit ClusterGrid(const ClusterGridDesc& desc);

        // slice 番目の、カメラに近い側と遠い側の境目（ビュー空間の奥行き）。slice は 0〜23。
        [[nodiscard]] float GetSliceNear(uint32_t slice) const;
        [[nodiscard]] float GetSliceFar(uint32_t slice) const;
        // ビュー空間の奥行きから、スライスの番号（0〜23。near より手前は 0、far より奥は 23）。
        [[nodiscard]] uint32_t ComputeSlice(float view_depth) const;
        // 画素と奥行きから、クラスタの番号（x + y * 16 + slice * 144）。
        [[nodiscard]] uint32_t ComputeClusterIndex(uint32_t pixel_x, uint32_t pixel_y, float view_depth,
                                                   uint32_t screen_width, uint32_t screen_height) const;
        // クラスタの 8 つの角を囲む箱（ビュー空間）。
        [[nodiscard]] ClusterBounds ComputeClusterBounds(uint32_t cluster_index) const;

        [[nodiscard]] const ClusterGridDesc& GetDesc() const noexcept
        {
            return this->desc;
        }

      private:
        ClusterGridDesc desc;
        // 対数のスライスの式 slice = log2(depth) * scale + bias。
        float slice_scale = 0.0f;
        float slice_bias = 0.0f;
        // log2(far / near) / 24。
        float log_step = 0.0f;
    };
}
