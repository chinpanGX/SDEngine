#include "pch.h"
#include "RenderPipeline/AtmosphereLuts.h"

#include <array>

#include "Core/Log.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        Result<std::unique_ptr<Rhi::ComputePipelineState>> CreatePipeline(Rhi::Device& device,
                                                                          const Rhi::RootSignature& root,
                                                                          Rhi::ShaderCompiler& compiler,
                                                                          const std::filesystem::path& file,
                                                                          const char* entry)
        {
            auto shader = compiler.Compile(file, entry, Rhi::ShaderStage::Compute);
            if (!shader)
            {
                LogError(shader.error().message);
                return std::unexpected(E_FAIL);
            }
            return Rhi::ComputePipelineState::Create(device, root, *shader);
        }

        Result<std::unique_ptr<Rhi::Buffer>> CreateLut(Rhi::Device& device, Rhi::DescriptorHeap& heap, uint32_t width,
                                                       uint32_t height)
        {
            auto buffer = Rhi::Buffer::Create(device, {.size_bytes = uint64_t{width} * height * 16,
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
            return buffer;
        }
    }

    AtmosphereLuts::AtmosphereLuts() = default;
    AtmosphereLuts::~AtmosphereLuts() = default;

    Result<std::unique_ptr<AtmosphereLuts>> AtmosphereLuts::Create(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                                   const Rhi::RootSignature& root,
                                                                   Rhi::ShaderCompiler& compiler,
                                                                   const std::filesystem::path& shader_directory)
    {
        std::unique_ptr<AtmosphereLuts> luts(new AtmosphereLuts());
        auto transmittance =
            CreateLut(device, heap, AtmosphereLutSizes::TRANSMITTANCE_W, AtmosphereLutSizes::TRANSMITTANCE_H);
        auto multi = CreateLut(device, heap, AtmosphereLutSizes::MULTI_SCATTERING, AtmosphereLutSizes::MULTI_SCATTERING);
        auto sky = CreateLut(device, heap, AtmosphereLutSizes::SKY_VIEW_W, AtmosphereLutSizes::SKY_VIEW_H);
        if (!transmittance || !multi || !sky)
        {
            return std::unexpected(E_FAIL);
        }
        luts->transmittance = std::move(*transmittance);
        luts->multi_scattering = std::move(*multi);
        luts->sky_view = std::move(*sky);

        const auto file = shader_directory / "Atmosphere.hlsl";
        auto p0 = CreatePipeline(device, root, compiler, file, "TransmittanceMain");
        auto p1 = CreatePipeline(device, root, compiler, file, "MultiScatteringMain");
        auto p2 = CreatePipeline(device, root, compiler, file, "SkyViewMain");
        if (!p0 || !p1 || !p2)
        {
            return std::unexpected(E_FAIL);
        }
        luts->transmittance_pipeline = std::move(*p0);
        luts->multi_scattering_pipeline = std::move(*p1);
        luts->sky_view_pipeline = std::move(*p2);
        return luts;
    }

    void AtmosphereLuts::Record(Rhi::CommandList& commands, const Rhi::RootSignature& root, uint32_t params_srv)
    {
        if (this->state != Rhi::ResourceState::UnorderedAccess)
        {
            commands.TransitionBuffer(*this->transmittance, this->state, Rhi::ResourceState::UnorderedAccess);
            commands.TransitionBuffer(*this->multi_scattering, this->state, Rhi::ResourceState::UnorderedAccess);
            commands.TransitionBuffer(*this->sky_view, this->state, Rhi::ResourceState::UnorderedAccess);
            this->state = Rhi::ResourceState::UnorderedAccess;
        }
        std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants = {};
        constants[0] = params_srv;
        constants[1] = this->transmittance->GetUavIndex();
        constants[2] = this->multi_scattering->GetUavIndex();
        constants[3] = this->sky_view->GetUavIndex();

        commands.SetComputePipeline(root, *this->transmittance_pipeline);
        commands.SetComputeRootConstants(constants);
        commands.Dispatch(AtmosphereLutSizes::TRANSMITTANCE_W / 8, AtmosphereLutSizes::TRANSMITTANCE_H / 8, 1);
        commands.UavBarrier(*this->transmittance);

        commands.SetComputePipeline(root, *this->multi_scattering_pipeline);
        commands.SetComputeRootConstants(constants);
        commands.Dispatch(AtmosphereLutSizes::MULTI_SCATTERING / 8, AtmosphereLutSizes::MULTI_SCATTERING / 8, 1);
        commands.UavBarrier(*this->multi_scattering);

        commands.SetComputePipeline(root, *this->sky_view_pipeline);
        commands.SetComputeRootConstants(constants);
        commands.Dispatch((AtmosphereLutSizes::SKY_VIEW_W + 7) / 8, (AtmosphereLutSizes::SKY_VIEW_H + 7) / 8, 1);
        commands.UavBarrier(*this->sky_view);
    }
}
