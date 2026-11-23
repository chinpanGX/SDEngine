#include "pch.h"

#include "RenderPipeline/ClusterGrid.h"

#include <algorithm>
#include <cmath>

#include "Core/Assert.h"

namespace SDEngine::RenderPipeline
{
    ClusterGrid::ClusterGrid(const ClusterGridDesc& desc_in) : desc(desc_in)
    {
        Check(desc_in.near_plane > 0.0f && desc_in.far_plane > desc_in.near_plane, "クラスタの near と far が不正");
        this->log_step = std::log2(desc_in.far_plane / desc_in.near_plane) / static_cast<float>(CLUSTER_COUNT_Z);
        this->slice_scale = 1.0f / this->log_step;
        this->slice_bias = -std::log2(desc_in.near_plane) * this->slice_scale;
    }

    float ClusterGrid::GetSliceNear(uint32_t slice) const
    {
        return this->desc.near_plane * std::exp2(this->log_step * static_cast<float>(slice));
    }

    float ClusterGrid::GetSliceFar(uint32_t slice) const
    {
        // 最後のスライスの遠い側は、丸めの誤差が出ないように far そのものにする。
        if (slice + 1 >= CLUSTER_COUNT_Z)
        {
            return this->desc.far_plane;
        }
        return this->GetSliceNear(slice + 1);
    }

    uint32_t ClusterGrid::ComputeSlice(float view_depth) const
    {
        const float depth = std::max(view_depth, this->desc.near_plane);
        const float slice = std::floor(std::log2(depth) * this->slice_scale + this->slice_bias);
        return static_cast<uint32_t>(std::clamp(slice, 0.0f, static_cast<float>(CLUSTER_COUNT_Z - 1)));
    }

    uint32_t ClusterGrid::ComputeClusterIndex(uint32_t pixel_x, uint32_t pixel_y, float view_depth,
                                              uint32_t screen_width, uint32_t screen_height) const
    {
        const uint32_t tile_x = std::min(pixel_x * CLUSTER_COUNT_X / std::max(screen_width, 1u), CLUSTER_COUNT_X - 1);
        const uint32_t tile_y = std::min(pixel_y * CLUSTER_COUNT_Y / std::max(screen_height, 1u), CLUSTER_COUNT_Y - 1);
        return tile_x + tile_y * CLUSTER_COUNT_X + this->ComputeSlice(view_depth) * (CLUSTER_COUNT_X * CLUSTER_COUNT_Y);
    }

    ClusterBounds ClusterGrid::ComputeClusterBounds(uint32_t cluster_index) const
    {
        const uint32_t tile_x = cluster_index % CLUSTER_COUNT_X;
        const uint32_t tile_y = (cluster_index / CLUSTER_COUNT_X) % CLUSTER_COUNT_Y;
        const uint32_t slice = cluster_index / (CLUSTER_COUNT_X * CLUSTER_COUNT_Y);
        // 画面の NDC。y は上が +1（タイルの 0 番が上）。
        const float ndc_xs[2] = {-1.0f + 2.0f * static_cast<float>(tile_x) / static_cast<float>(CLUSTER_COUNT_X),
                                 -1.0f + 2.0f * static_cast<float>(tile_x + 1) / static_cast<float>(CLUSTER_COUNT_X)};
        const float ndc_ys[2] = {1.0f - 2.0f * static_cast<float>(tile_y) / static_cast<float>(CLUSTER_COUNT_Y),
                                 1.0f - 2.0f * static_cast<float>(tile_y + 1) / static_cast<float>(CLUSTER_COUNT_Y)};
        const float depths[2] = {this->GetSliceNear(slice), this->GetSliceFar(slice)};
        ClusterBounds bounds;
        bounds.min = {1e30f, 1e30f, 1e30f};
        bounds.max = {-1e30f, -1e30f, -1e30f};
        for (const float depth : depths)
        {
            for (const float ndc_x : ndc_xs)
            {
                for (const float ndc_y : ndc_ys)
                {
                    const float x = ndc_x * depth * this->desc.tan_half_fov_y * this->desc.aspect;
                    const float y = ndc_y * depth * this->desc.tan_half_fov_y;
                    bounds.min = {std::min(bounds.min.x, x), std::min(bounds.min.y, y), std::min(bounds.min.z, depth)};
                    bounds.max = {std::max(bounds.max.x, x), std::max(bounds.max.y, y), std::max(bounds.max.z, depth)};
                }
            }
        }
        return bounds;
    }
}
