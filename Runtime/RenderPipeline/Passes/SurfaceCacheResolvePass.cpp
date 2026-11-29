#include "pch.h"

#include "RenderPipeline/Passes/SurfaceCacheResolvePass.h"

#include <array>
#include <cstring>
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
        // シェーダの numthreads（8x8）の 1 辺と同じ。
        constexpr uint32_t GROUP_SIZE = 8;
    }

    Result<std::unique_ptr<SurfaceCacheResolvePass>> SurfaceCacheResolvePass::Create(
        Rhi::Device& device, const Rhi::RootSignature& root, Rhi::ShaderCompiler& compiler,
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
        std::unique_ptr<SurfaceCacheResolvePass> self(new SurfaceCacheResolvePass());
        self->root = &root;
        self->pipeline = std::move(*pipeline);
        return self;
    }

    SurfaceCacheResolvePass::~SurfaceCacheResolvePass() = default;

    void SurfaceCacheResolvePass::Record(Rhi::CommandList& commands, const Rhi::DescriptorHeap& heap,
                                         const SurfaceCacheResolveConstants& constants) const
    {
        if (constants.output_width == 0 || constants.output_height == 0)
        {
            return;
        }
        std::array<uint32_t, 24> values = {};
        std::memcpy(values.data(), &constants, sizeof(constants));
        commands.SetDescriptorHeaps(heap);
        commands.SetComputePipeline(*this->root, *this->pipeline);
        commands.SetComputeRootConstants(values);
        commands.Dispatch((constants.output_width + GROUP_SIZE - 1) / GROUP_SIZE,
                          (constants.output_height + GROUP_SIZE - 1) / GROUP_SIZE, 1);
    }
}
