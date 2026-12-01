#include "pch.h"

#include "RenderPipeline/Passes/RayTracedShadowPass.h"

#include <array>
#include <bit>
#include <filesystem>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        // シェーダの 1 グループのスレッド数（RayTracedShadow.hlsl の numthreads と合わせる）。
        constexpr uint32_t THREADS_PER_GROUP = 64;
    }

    Result<std::unique_ptr<RayTracedShadowPass>> RayTracedShadowPass::Create(Rhi::Device& device,
                                                                             const Rhi::RootSignature& root,
                                                                             Rhi::ShaderCompiler& compiler,
                                                                             const std::filesystem::path& shader_path)
    {
        const auto shader = compiler.Compile(shader_path, "CSMain", Rhi::ShaderStage::Compute);
        if (!shader)
        {
            return std::unexpected(E_FAIL);
        }
        auto pipeline = Rhi::ComputePipelineState::Create(device, root, *shader);
        if (!pipeline)
        {
            return std::unexpected(pipeline.error());
        }
        std::unique_ptr<RayTracedShadowPass> self(new RayTracedShadowPass());
        self->root = &root;
        self->pipeline = std::move(*pipeline);
        return self;
    }

    RayTracedShadowPass::~RayTracedShadowPass() = default;

    void RayTracedShadowPass::Record(Rhi::CommandList& commands, const Rhi::DescriptorHeap& heap,
                                     Rhi::DescriptorIndex samples_srv, Rhi::DescriptorIndex output_uav,
                                     uint32_t sample_count, Rhi::DescriptorIndex tlas_srv, const Float3& to_light) const
    {
        const std::array<uint32_t, 24> constants = {
            samples_srv,
            output_uav,
            sample_count,
            tlas_srv,
            std::bit_cast<uint32_t>(to_light.x),
            std::bit_cast<uint32_t>(to_light.y),
            std::bit_cast<uint32_t>(to_light.z),
        }; // 残りは 0（ルート定数は 24 個）
        commands.SetDescriptorHeaps(heap);
        commands.SetComputePipeline(*this->root, *this->pipeline);
        commands.SetComputeRootConstants(constants);
        commands.Dispatch((sample_count + THREADS_PER_GROUP - 1) / THREADS_PER_GROUP, 1, 1);
    }
}
