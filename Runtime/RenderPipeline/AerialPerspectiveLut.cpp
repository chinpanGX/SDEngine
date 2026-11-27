#include "pch.h"
#include "RenderPipeline/AerialPerspectiveLut.h"

#include <array>

#include "Core/Log.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    AerialPerspectiveLut::AerialPerspectiveLut() = default;
    AerialPerspectiveLut::~AerialPerspectiveLut() = default;

    Result<std::unique_ptr<AerialPerspectiveLut>> AerialPerspectiveLut::Create(
        Rhi::Device& device, Rhi::DescriptorHeap& heap, const Rhi::RootSignature& root, Rhi::ShaderCompiler& compiler,
        const std::filesystem::path& shader_directory)
    {
        std::unique_ptr<AerialPerspectiveLut> result(new AerialPerspectiveLut());
        const uint64_t texels = uint64_t{AerialPerspectiveSettings::SIZE} * AerialPerspectiveSettings::SIZE *
                                AerialPerspectiveSettings::SLICE_COUNT;
        auto buffer = Rhi::Buffer::Create(device, {.size_bytes = texels * 16,
                                                   .heap = Rhi::BufferHeap::Default,
                                                   .stride = 16,
                                                   .allow_unordered_access = true});
        if (!buffer)
        {
            return std::unexpected(buffer.error());
        }
        if (auto uav = (*buffer)->CreateUav(heap); !uav)
        {
            return std::unexpected(uav.error());
        }
        auto shader =
            compiler.Compile(shader_directory / "AerialPerspectiveLut.hlsl", "CSMain", Rhi::ShaderStage::Compute);
        if (!shader)
        {
            LogError(shader.error().message);
            return std::unexpected(E_FAIL);
        }
        auto pipeline = Rhi::ComputePipelineState::Create(device, root, *shader);
        if (!pipeline)
        {
            return std::unexpected(pipeline.error());
        }
        result->lut = std::move(*buffer);
        result->pipeline = std::move(*pipeline);
        return result;
    }

    void AerialPerspectiveLut::Record(Rhi::CommandList& commands, const Rhi::RootSignature& root,
                                      uint32_t frame_ring_srv, uint32_t frame_ring_offset, uint32_t params_srv,
                                      AtmosphereLuts& atmosphere)
    {
        if (this->state != Rhi::ResourceState::UnorderedAccess)
        {
            commands.TransitionBuffer(*this->lut, this->state, Rhi::ResourceState::UnorderedAccess);
            this->state = Rhi::ResourceState::UnorderedAccess;
        }
        // 並びは Shaders/AerialPerspectiveLut.hlsl のルート定数と同じ。
        std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants = {};
        constants[0] = frame_ring_srv;
        constants[1] = frame_ring_offset;
        constants[2] = params_srv;
        constants[3] = atmosphere.GetTransmittance().GetUavIndex();
        constants[4] = atmosphere.GetMultiScattering().GetUavIndex();
        constants[5] = this->lut->GetUavIndex();
        commands.SetComputePipeline(root, *this->pipeline);
        commands.SetComputeRootConstants(constants);
        commands.Dispatch(AerialPerspectiveSettings::SIZE / 8, AerialPerspectiveSettings::SIZE / 8, 1);
        commands.UavBarrier(*this->lut);
    }
}
