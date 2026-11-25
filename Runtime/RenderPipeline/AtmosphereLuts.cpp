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
                                                       uint32_t height, uint32_t stride = 16)
        {
            auto buffer = Rhi::Buffer::Create(device, {.size_bytes = uint64_t{width} * height * stride,
                                                       .heap = Rhi::BufferHeap::Default,
                                                       .stride = stride,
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
        auto multi =
            CreateLut(device, heap, AtmosphereLutSizes::MULTI_SCATTERING, AtmosphereLutSizes::MULTI_SCATTERING);
        auto sky = CreateLut(device, heap, AtmosphereLutSizes::SKY_VIEW_W, AtmosphereLutSizes::SKY_VIEW_H);
        if (!transmittance || !multi || !sky)
        {
            return std::unexpected(E_FAIL);
        }
        luts->transmittance = std::move(*transmittance);
        luts->multi_scattering = std::move(*multi);
        luts->sky_view = std::move(*sky);
        auto cube = CreateLut(device, heap, EnvironmentSizes::CUBE_TEXELS, 1, HALF4_STRIDE);
        auto sh9 = CreateLut(device, heap, 9, 1);
        auto prefilter = CreateLut(device, heap, EnvironmentSizes::PrefilterTexels(), 1, HALF4_STRIDE);
        auto dfg = CreateLut(device, heap, EnvironmentSizes::DFG, EnvironmentSizes::DFG, HALF2_STRIDE);
        if (!cube || !sh9 || !prefilter || !dfg)
        {
            return std::unexpected(E_FAIL);
        }
        luts->env_cube = std::move(*cube);
        luts->sh9 = std::move(*sh9);
        luts->prefilter = std::move(*prefilter);
        luts->dfg = std::move(*dfg);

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

        const auto env_file = shader_directory / "Environment.hlsl";
        auto e0 = CreatePipeline(device, root, compiler, env_file, "CubeMain");
        auto e1 = CreatePipeline(device, root, compiler, env_file, "Sh9Main");
        auto e2 = CreatePipeline(device, root, compiler, env_file, "PrefilterMain");
        auto e3 = CreatePipeline(device, root, compiler, env_file, "DfgMain");
        if (!e0 || !e1 || !e2 || !e3)
        {
            return std::unexpected(E_FAIL);
        }
        luts->cube_pipeline = std::move(*e0);
        luts->sh9_pipeline = std::move(*e1);
        luts->prefilter_pipeline = std::move(*e2);
        luts->dfg_pipeline = std::move(*e3);
        return luts;
    }

    void AtmosphereLuts::TransitionToUav(Rhi::CommandList& commands)
    {
        if (this->state != Rhi::ResourceState::UnorderedAccess)
        {
            commands.TransitionBuffer(*this->transmittance, this->state, Rhi::ResourceState::UnorderedAccess);
            commands.TransitionBuffer(*this->multi_scattering, this->state, Rhi::ResourceState::UnorderedAccess);
            commands.TransitionBuffer(*this->sky_view, this->state, Rhi::ResourceState::UnorderedAccess);
            for (Rhi::Buffer* b : {this->env_cube.get(), this->sh9.get(), this->prefilter.get(), this->dfg.get()})
            {
                commands.TransitionBuffer(*b, this->state, Rhi::ResourceState::UnorderedAccess);
            }
            this->state = Rhi::ResourceState::UnorderedAccess;
        }
    }

    void AtmosphereLuts::RecordLuts(Rhi::CommandList& commands, const Rhi::RootSignature& root, uint32_t params_srv)
    {
        this->TransitionToUav(commands);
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

    void AtmosphereLuts::RecordCube(Rhi::CommandList& commands, const Rhi::RootSignature& root, uint32_t params_srv,
                                    std::span<const uint32_t> faces, bool swap)
    {
        this->TransitionToUav(commands);
        // 環境光。キューブ → SH9 とプリフィルタ（6 面そろったときだけ。キューブを読む）。DFG は下で最初の 1
        // 回だけ積む。
        std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> env = {};
        env[0] = params_srv;
        env[1] = this->env_cube->GetUavIndex();
        env[2] = this->sky_view->GetUavIndex();
        env[3] = this->sh9->GetUavIndex();
        env[4] = this->prefilter->GetUavIndex();
        env[5] = this->dfg->GetUavIndex();
        if (!faces.empty())
        {
            commands.SetComputePipeline(root, *this->cube_pipeline);
            for (const uint32_t face : faces)
            {
                env[9] = face;
                commands.SetComputeRootConstants(env);
                commands.Dispatch((EnvironmentSizes::CUBE_TEXELS / 6 + 63) / 64, 1, 1);
            }
            commands.UavBarrier(*this->env_cube);
        }
        env[9] = 0;

        if (swap)
        {
            commands.SetComputePipeline(root, *this->sh9_pipeline);
            commands.SetComputeRootConstants(env);
            commands.Dispatch(1, 1, 1);
            commands.UavBarrier(*this->sh9);

            commands.SetComputePipeline(root, *this->prefilter_pipeline);
            commands.SetComputeRootConstants(env);
            commands.Dispatch((EnvironmentSizes::PrefilterTexels() + 63) / 64, 1, 1);
            commands.UavBarrier(*this->prefilter);
        }

        // DFG は大気に依らないので最初の 1 回だけ（解像度は定数で、実行中に変わらない）。
        if (!this->dfg_built)
        {
            commands.SetComputePipeline(root, *this->dfg_pipeline);
            commands.SetComputeRootConstants(env);
            commands.Dispatch(EnvironmentSizes::DFG / 8, EnvironmentSizes::DFG / 8, 1);
            commands.UavBarrier(*this->dfg);
            this->dfg_built = true;
        }
    }
}
