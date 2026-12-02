#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>

#include "Core/Result.h"

namespace SDEngine::RenderHardwareInterface
{
    class CommandList;
    class ComputePipelineState;
    class DescriptorHeap;
    class Device;
    class RootSignature;
    class ShaderCompiler;
}

namespace SDEngine::RenderPipeline
{
    // SCGI のキャッシュの compute が共有するルート定数。
    // 並びは Shaders/SurfaceCache/SurfaceCacheCommon.hlsli の SurfaceCacheConstants と同じ。
    struct SurfaceCachePassConstants
    {
        uint32_t patch_table_uav = 0;
        uint32_t geometry_uav = 0;
        uint32_t counter_uav = 0;
        uint32_t update_list_uav = 0;
        uint32_t sample_buffer_srv = 0;
        uint32_t sample_total = 0;
        uint32_t tlas_index = 0;
        uint32_t instance_table_index = 0;
        uint32_t material_table_index = 0;
        uint32_t light_table_index = 0;
        uint32_t light_count = 0;
        uint32_t sampler_index = 0;
        uint32_t sky_sh_index = 0;
        uint32_t frame_index = 0;
        uint32_t mode = 0;
        // 下位 16 bit がふだんのレイの数、上位 16 bit が Warm Up のレイの数（SurfaceCacheKey.h の RAY_COUNT_SHIFT）。
        uint32_t ray_count = 0;
        float camera_position[3] = {};
        float clipmap_size = 0.0f;
        float temporal_smoothing = 0.0f;
        uint32_t distance_fallback = 0;
        uint32_t patch_budget = 0;
        uint32_t seed = 0;
    };
    static_assert(sizeof(SurfaceCachePassConstants) == 96);

    inline constexpr uint32_t SURFACE_CACHE_MODE_DEFAULT = 0;
    inline constexpr uint32_t SURFACE_CACHE_MODE_RESET = 1;
    inline constexpr uint32_t SURFACE_CACHE_MODE_SECOND = 2;

    // SCGI のキャッシュの compute パス 1 つ（Allocate、Schedule、Trace、Evict が同じ形）。
    class SurfaceCachePass
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<SurfaceCachePass>> Create(
            RenderHardwareInterface::Device& device, const RenderHardwareInterface::RootSignature& root,
            RenderHardwareInterface::ShaderCompiler& compiler, const std::filesystem::path& shader_path);
        ~SurfaceCachePass();
        SurfaceCachePass(const SurfaceCachePass&) = delete;
        SurfaceCachePass& operator=(const SurfaceCachePass&) = delete;

        // thread_count 個のスレッド（64 個ごとに 1 グループ）を起こす。0 なら何もしない。
        void Record(RenderHardwareInterface::CommandList& commands, const RenderHardwareInterface::DescriptorHeap& heap,
                    const SurfaceCachePassConstants& constants, uint32_t thread_count) const;

      private:
        SurfaceCachePass() = default;

        const RenderHardwareInterface::RootSignature* root = nullptr;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> pipeline;
    };
}
