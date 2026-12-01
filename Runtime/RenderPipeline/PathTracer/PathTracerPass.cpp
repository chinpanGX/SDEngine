#include "pch.h"

#include "RenderPipeline/PathTracer/PathTracerPass.h"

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

    static_assert(sizeof(PathTracerPassConstants) == 16 * sizeof(uint32_t));

    PathTracerPass::~PathTracerPass() = default;

    Result<std::unique_ptr<PathTracerPass>> PathTracerPass::Create(Rhi::Device& device, const Rhi::RootSignature& root,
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
        std::unique_ptr<PathTracerPass> self(new PathTracerPass());
        self->root = &root;
        self->pipeline = std::move(*pipeline);
        return self;
    }

    void PathTracerPass::Record(Rhi::CommandList& commands, Rhi::DescriptorHeap& heap,
                                const PathTracerPassConstants& constants) const
    {
        // ルート定数は 24 個。残りは 0。
        std::array<uint32_t, 24> values = {};
        std::memcpy(values.data(), &constants, sizeof(constants));
        commands.SetDescriptorHeaps(heap);
        commands.SetComputePipeline(*this->root, *this->pipeline);
        commands.SetComputeRootConstants(values);
        commands.Dispatch((constants.width + 7) / 8, (constants.height + 7) / 8, 1);
    }
}
