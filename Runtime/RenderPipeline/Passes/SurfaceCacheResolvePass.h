#pragma once

#include <cstddef>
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
    // SCGI の Resolve、ATrous、Temporal、Upsample の値（FR-GI-04 の決めたこと 3 の 1 つの構造体）。
    struct SurfaceCacheResolveSettings
    {
        // À-Trous の回数。間隔は 1、2、4、8（2 の回数乗）。
        uint32_t a_trous_iterations = 4;
        // 深度の差の許容（相対）。これを超える隣は重みを 0 に近づける。
        float depth_relative_sigma = 0.01f;
        // 法線の重み pow(max(dot, 0), normal_power)。
        float normal_power = 32.0f;
        // Temporal で今のフレームを混ぜる割合。Cornell Box での時間方向のゆらぎは、3 回と 0.1 で 0.0545、3 回と 0.02 で
        // 0.0199、4 回と 0.02 で 0.0144、5 回と 0.05 で 0.0189（パストレーサとの差は 0.2393 に増える）。2026-12-04
        // の測定。
        float temporal_alpha = 0.02f;
        // Upsample で間接拡散に掛ける倍率（Volume の Intensity。FR-GI-05）。履歴には掛けない。
        float intensity = 1.0f;
    };

    // Resolve 系の compute が共有するルート定数（24 個の uint）。
    // 並びは Shaders/SurfaceCache/SurfaceCacheResolveCommon.hlsli の SurfaceCacheResolveConstants と同じ。
    struct SurfaceCacheResolveConstants
    {
        uint32_t input_srv = 0xFFFFFFFFu;
        uint32_t output_uav = 0xFFFFFFFFu;
        uint32_t depth_srv = 0xFFFFFFFFu;
        uint32_t normal_srv = 0xFFFFFFFFu;
        uint32_t history_srv = 0xFFFFFFFFu;
        uint32_t motion_srv = 0xFFFFFFFFu;
        uint32_t patch_table_uav = 0;
        uint32_t sky_sh_index = 0;
        uint32_t frame_ring_index = 0;
        uint32_t frame_ring_offset = 0;
        uint32_t output_width = 0;
        uint32_t output_height = 0;
        uint32_t input_width = 0;
        uint32_t input_height = 0;
        // HLSL の cbuffer の float3 は 16 バイトの境界をまたげないので、camera_position は 16 バイトの境界から始める。
        uint32_t step = 1;
        float depth_relative_sigma = 0.0f;
        float camera_position[3] = {};
        float clipmap_size = 0.0f;
        float normal_power = 0.0f;
        float temporal_alpha = 0.0f;
        uint32_t history_valid = 0;
        // Upsample で掛ける倍率（DeferredLighting のルート定数が満杯のため、ここで掛ける）。
        float intensity = 1.0f;
    };
    static_assert(sizeof(SurfaceCacheResolveConstants) == 96);
    static_assert(offsetof(SurfaceCacheResolveConstants, camera_position) % 16 == 0);

    // Resolve 系の compute パス 1 つ（8x8 のグループで、出力の画素ごとに 1 スレッド）。
    class SurfaceCacheResolvePass
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<SurfaceCacheResolvePass>> Create(
            RenderHardwareInterface::Device& device, const RenderHardwareInterface::RootSignature& root,
            RenderHardwareInterface::ShaderCompiler& compiler, const std::filesystem::path& shader_path);
        ~SurfaceCacheResolvePass();
        SurfaceCacheResolvePass(const SurfaceCacheResolvePass&) = delete;
        SurfaceCacheResolvePass& operator=(const SurfaceCacheResolvePass&) = delete;

        // constants.output_width x output_height 個のスレッドを起こす。どちらかが 0 なら何もしない。
        void Record(RenderHardwareInterface::CommandList& commands, const RenderHardwareInterface::DescriptorHeap& heap,
                    const SurfaceCacheResolveConstants& constants) const;

      private:
        SurfaceCacheResolvePass() = default;

        const RenderHardwareInterface::RootSignature* root = nullptr;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> pipeline;
    };
}
