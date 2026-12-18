#include "pch.h"
#include "RenderPipeline/ScreenSpace/GtaoPass.h"

#include <array>
#include <bit>
#include <span>

#include "Core/Log.h"
#include "RenderGraph/QueueType.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/ResourceState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/ScreenSpace/ScreenSpaceAmbientOcclusion.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        Result<std::unique_ptr<Rhi::GraphicsPipelineState>> CreateR32Pipeline(Rhi::Device& device,
                                                                              const Rhi::RootSignature& root,
                                                                              Rhi::ShaderCompiler& compiler,
                                                                              const std::filesystem::path& path)
        {
            auto vertex = compiler.Compile(path, "VSMain", Rhi::ShaderStage::Vertex);
            auto pixel = compiler.Compile(path, "PSMain", Rhi::ShaderStage::Pixel);
            if (!vertex || !pixel)
            {
                return std::unexpected(E_FAIL); // 詳細はコンパイラのログ
            }
            Rhi::GraphicsPipelineOptions options;
            options.double_sided = true; // フルスクリーンの三角形は、裏表を見ない
            return Rhi::GraphicsPipelineState::Create(device, root, *vertex, *pixel, Rhi::Format::R32Float, options);
        }

        // 半解像度の AO の持続テクスチャを、大きさが変わったときだけ作り直す。
        Result<void> EnsureHalfAo(GtaoResources& resources, uint32_t width, uint32_t height)
        {
            if (resources.half_ao && resources.half_ao->GetWidth() == width && resources.half_ao->GetHeight() == height)
            {
                return {};
            }
            auto texture = Rhi::Texture::CreateStorage2D(*resources.device, width, height, Rhi::Format::R32Float);
            if (!texture)
            {
                return std::unexpected(texture.error());
            }
            if (auto uav = (*texture)->CreateUav(*resources.heap); !uav)
            {
                return std::unexpected(uav.error());
            }
            if (auto srv = (*texture)->CreateSrv(*resources.heap); !srv)
            {
                return std::unexpected(srv.error());
            }
            if (resources.half_ao)
            {
                resources.retired.push_back(std::move(resources.half_ao));
            }
            resources.half_ao = std::move(*texture);
            return {};
        }

        // 半解像度の GTAO（Compute）。output のハンドルは setup で決まる。
        struct GtaoExecute
        {
            const GtaoResources* resources = nullptr; // execute のキャプチャを上限に収めるため、ポインタで持つ
            GtaoInputs inputs;
            float radius = 0.0f;
            float intensity = 0.0f;
            float falloff_distance = 0.0f;
            RenderGraph::TextureHandle output;

            void operator()(RenderGraph::RenderGraphContext& context) const
            {
                auto& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*this->resources->heap);
                commands.SetComputePipeline(*this->resources->root, *this->resources->gtao);
                // Gtao.hlsl の冒頭の並び。
                const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants = {
                    this->inputs.ring_index,
                    this->inputs.frame_offset,
                    context.GetSrvIndex(this->inputs.half_depth.texture),
                    context.GetSrvIndex(this->inputs.gbuffer2),
                    context.GetTexture(this->inputs.depth).GetStencilSrvIndex(),
                    std::bit_cast<uint32_t>(this->radius),
                    std::bit_cast<uint32_t>(this->intensity),
                    std::bit_cast<uint32_t>(this->falloff_distance),
                    this->inputs.toon_receive ? 1u : 0u,
                    this->inputs.half_depth.width,
                    this->inputs.half_depth.height,
                    context.GetTexture(this->output).GetUavIndex()};
                commands.SetComputeRootConstants(std::span<const uint32_t>(constants));
                commands.Dispatch((this->inputs.half_depth.width + 7) / 8, (this->inputs.half_depth.height + 7) / 8, 1);
            }
        };

        // フル解像度へ戻す。output のハンドルは setup で決まる。
        struct GtaoUpsampleExecute
        {
            const GtaoResources* resources = nullptr; // execute のキャプチャを上限に収めるため、ポインタで持つ
            GtaoInputs inputs;
            RenderGraph::TextureHandle half_ao;
            RenderGraph::TextureHandle output;

            void operator()(RenderGraph::RenderGraphContext& context) const
            {
                auto& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*this->resources->heap);
                commands.SetPipeline(*this->resources->root, *this->resources->upsample,
                                     context.GetTexture(this->output));
                commands.SetViewportAndScissor(this->inputs.width, this->inputs.height);
                // GtaoUpsample.hlsl の冒頭の並び。
                const Rhi::Texture& depth = context.GetTexture(this->inputs.depth);
                const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants = {
                    context.GetSrvIndex(this->half_ao),
                    context.GetSrvIndex(this->inputs.half_depth.texture),
                    depth.GetSrvIndex(),
                    depth.GetStencilSrvIndex(),
                    this->inputs.toon_receive ? 1u : 0u,
                    this->inputs.half_depth.width,
                    this->inputs.half_depth.height};
                commands.SetRootConstants(std::span<const uint32_t>(constants));
                commands.Draw(3);
            }
        };
    }

    Result<std::unique_ptr<Rhi::ComputePipelineState>> CreateGtaoPipeline(Rhi::Device& device,
                                                                          const Rhi::RootSignature& root,
                                                                          Rhi::ShaderCompiler& compiler,
                                                                          const std::filesystem::path& shader_directory)
    {
        auto compute =
            compiler.Compile(shader_directory / "ScreenSpace" / "Gtao.hlsl", "CSMain", Rhi::ShaderStage::Compute);
        if (!compute)
        {
            return std::unexpected(E_FAIL); // 詳細はコンパイラのログ
        }
        return Rhi::ComputePipelineState::Create(device, root, *compute);
    }

    Result<std::unique_ptr<Rhi::GraphicsPipelineState>> CreateGtaoUpsamplePipeline(
        Rhi::Device& device, const Rhi::RootSignature& root, Rhi::ShaderCompiler& compiler,
        const std::filesystem::path& shader_directory)
    {
        return CreateR32Pipeline(device, root, compiler, shader_directory / "ScreenSpace" / "GtaoUpsample.hlsl");
    }

    RenderGraph::TextureHandle AddGtaoComputePass(RenderGraph::RenderGraph& graph, GtaoResources& resources,
                                                  const GtaoInputs& inputs, const ScreenSpaceAmbientOcclusion& settings)
    {
        if (auto ensured = EnsureHalfAo(resources, inputs.half_depth.width, inputs.half_depth.height); !ensured)
        {
            LogError(
                std::format("GTAO の半解像度のテクスチャを作れない: 0x{:08X}", static_cast<uint32_t>(ensured.error())));
            return {};
        }
        // 作った直後は CopyDest（Texture::CreateStorage2D の初期状態）なので、最初のフレームだけ CopyDest
        // から取り込む。
        const bool fresh = resources.half_ao->GetState() == Rhi::ToD3D12State(Rhi::ResourceState::CopyDest);
        const RenderGraph::TextureHandle half_ao = graph.ImportTexture(
            "GTAO Half", {.width = inputs.half_depth.width,
                          .height = inputs.half_depth.height,
                          .format = Rhi::Format::R32Float,
                          .initial_state = fresh ? Rhi::ResourceState::CopyDest : Rhi::ResourceState::UnorderedAccess,
                          .final_state = Rhi::ResourceState::UnorderedAccess});
        graph.SetImportedTexture(half_ao, *resources.half_ao);
        // AddPass は setup を呼んでから execute を受け取るので、setup が作ったハンドルを execute に書き込める。
        GtaoExecute gtao{
            &resources, inputs, settings.radius.value, settings.intensity.value, settings.falloff_distance.value, {}};
        graph.AddPass(
            "GTAO",
            [&gtao, half_ao, &inputs](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(inputs.half_depth.texture, RenderGraph::Access::ComputeShaderRead);
                builder.Read(inputs.gbuffer2, RenderGraph::Access::ComputeShaderRead);
                builder.Read(inputs.depth, RenderGraph::Access::ComputeShaderRead);
                builder.Write(half_ao, RenderGraph::Access::UnorderedAccess);
                builder.SetQueue(RenderGraph::QueueType::Compute);
                gtao.output = half_ao;
            },
            std::move(gtao));
        return half_ao;
    }

    RenderGraph::TextureHandle AddGtaoUpsamplePass(RenderGraph::RenderGraph& graph, GtaoResources& resources,
                                                   const GtaoInputs& inputs, RenderGraph::TextureHandle half_ao)
    {
        if (!half_ao.IsValid())
        {
            return {};
        }
        GtaoUpsampleExecute upsample{&resources, inputs, half_ao, {}};
        RenderGraph::TextureHandle output;
        graph.AddPass(
            "GTAO Upsample",
            [&upsample, &output, &inputs, half_ao](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(half_ao);
                builder.Read(inputs.half_depth.texture);
                builder.Read(inputs.depth);
                output =
                    builder.Create("Ambient Occlusion",
                                   {.width = inputs.width, .height = inputs.height, .format = Rhi::Format::R32Float});
                builder.Write(output);
                upsample.output = output;
            },
            std::move(upsample));
        return output;
    }

    RenderGraph::TextureHandle AddGtaoPasses(RenderGraph::RenderGraph& graph, GtaoResources& resources,
                                             const GtaoInputs& inputs, const ScreenSpaceAmbientOcclusion& settings)
    {
        return AddGtaoUpsamplePass(graph, resources, inputs, AddGtaoComputePass(graph, resources, inputs, settings));
    }
}
