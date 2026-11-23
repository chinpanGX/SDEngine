#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "Core/Math.h"
#include "RenderPipeline/Shadows/ShadowSettings.h"

namespace SDEngine::RenderPipeline
{
    // アトラスに影を割り当てたいライト 1 つ分（Point か Spot）。
    struct ShadowAtlasLightInput
    {
        // 呼び出し側の番号（PunctualLightGpu の並びの番号）。結果にそのまま返す。
        uint32_t light_index = 0;
        bool is_point = true;
        Float3 position;
        // Spot の向き（光源から外へ向かう単位ベクトル）。Point は使わない。
        Float3 spot_direction = {0, 0, 1};
        // Spot の外側の角度（度。全角）。Point は使わない。
        float spot_angle = 30.0f;
        // 届く距離（m）。影の遠い面になる。
        float range = 10.0f;
    };

    // アトラスの中の 1 枚のタイル。Point は 6 枚（+X、-X、+Y、-Y、+Z、-Z の順）、Spot は 1 枚。
    struct ShadowAtlasTile
    {
        // アトラスの中の左上と大きさ（画素）。
        uint32_t x = 0;
        uint32_t y = 0;
        uint32_t size = 0;
        // ワールドからタイルのクリップ空間へ（Reverse-Z の透視投影）。
        Matrix4x4 view_projection;
        // 距離 1 での 1 テクセルのワールドの大きさ（m）。
        float texel_size_at_unit_distance = 0.0f;
        uint32_t light_index = 0;
    };

    // 割り当てたライト 1 つ分。タイルは tiles[first_tile] から tile_count 枚。
    struct ShadowAtlasLight
    {
        uint32_t light_index = 0;
        uint32_t first_tile = 0;
        uint32_t tile_count = 0;
    };

    // 割り当ての結果。配列は使い回す（毎フレームの確保をしない。NFR-11）。
    struct ShadowAtlas
    {
        std::vector<ShadowAtlasTile> tiles;
        std::vector<ShadowAtlasLight> lights;
        // 距離で並べるための作業用。
        std::vector<uint32_t> order;
        std::vector<float> distances;
    };

    // タイルの数の上限（アトラスの 1 辺 / タイルの 1 辺 の 2 乗）。
    [[nodiscard]] uint32_t GetMaxShadowAtlasTiles(const ShadowSettings& settings) noexcept;

    // lights のうち、入るだけをカメラに近い順に割り当てる。入りきらないライトは、遠いほうを捨てる。atlas の前の中身は
    // 消す（容量は残す）。
    void AllocateShadowAtlas(std::span<const ShadowAtlasLightInput> lights, const Float3& camera_position,
                             const ShadowSettings& settings, ShadowAtlas& atlas);
}
