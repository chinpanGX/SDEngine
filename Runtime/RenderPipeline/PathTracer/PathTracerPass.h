#pragma once

#include <array>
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
    // パストレーサの compute パス（FR-GI-02）。DXR 1.1 のインライン RayQuery で、蓄積のバッファに足す。
    // ルート定数の並びは PathTracer.hlsl の PathTracerConstants と同じ。
    struct PathTracerPassConstants
    {
        uint32_t output_uav = 0;
        uint32_t tlas = 0;
        uint32_t instance_table = 0;
        uint32_t material_table = 0;
        uint32_t light_table = 0;
        uint32_t light_count = 0;
        uint32_t scene_buffer = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        // 今までに蓄積したサンプルの数。
        uint32_t sample_base = 0;
        // このディスパッチで足すサンプルの数。
        uint32_t sample_count = 0;
        uint32_t seed = 0;
        uint32_t mode = 0;
        uint32_t max_bounces = 0;
        uint32_t sampler = 0;
        // 1 なら、前の蓄積を捨てて書き直す。
        uint32_t reset = 0;
    };

    class PathTracerPass
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<PathTracerPass>> Create(
            RenderHardwareInterface::Device& device, const RenderHardwareInterface::RootSignature& root,
            RenderHardwareInterface::ShaderCompiler& compiler, const std::filesystem::path& shader_path);
        ~PathTracerPass();
        PathTracerPass(const PathTracerPass&) = delete;
        PathTracerPass& operator=(const PathTracerPass&) = delete;

        void Record(RenderHardwareInterface::CommandList& commands, RenderHardwareInterface::DescriptorHeap& heap,
                    const PathTracerPassConstants& constants) const;

      private:
        PathTracerPass() = default;

        const RenderHardwareInterface::RootSignature* root = nullptr;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> pipeline;
    };
}
