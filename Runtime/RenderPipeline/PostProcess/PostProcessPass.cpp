#include "pch.h"

#include "RenderPipeline/PostProcess/PostProcessPass.h"

#include <array>
#include <bit>

#include "Core/Log.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        constexpr Rhi::Format UBER_FORMAT = Rhi::Format::Rgba16Float;

        // まだ作っていない効果のスタブ（D-PP-01 の順。関数の並びが順序を表す）。Volume のオーバーライド
        // （Exposure、Depth Of Field など）ができたら、各関数の中で AddVolumePass<T>（FR-VOL-04）でパスを足す。
        void AddExposureStub(RenderGraph::RenderGraph&, const VolumeStack&)
        {
        } // FR-PP-03
        void AddDepthOfFieldStub(RenderGraph::RenderGraph&, const VolumeStack&)
        {
        } // FR-PP-05
        void AddMotionBlurStub(RenderGraph::RenderGraph&, const VolumeStack&)
        {
        } // FR-PP-05
        void AddPaniniProjectionStub(RenderGraph::RenderGraph&, const VolumeStack&)
        {
        } // FR-PP-05
        void AddBloomStub(RenderGraph::RenderGraph&, const VolumeStack&)
        {
        } // FR-PP-04
        void AddScreenSpaceLensFlareStub(RenderGraph::RenderGraph&, const VolumeStack&)
        {
        } // FR-PP-04

        // Uber の中の効果（D-PP-01 の順。LUT の適用の前後）と、Final の Film Grain。実装は FR-PP-02。
        void UberLensDistortionStub()
        {
        }
        void UberChromaticAberrationStub()
        {
        }
        void UberBloomCompositeStub()
        {
        }
        void UberVignetteStub()
        {
        }
        void FinalFilmGrainStub()
        {
        }

        Result<std::unique_ptr<Rhi::GraphicsPipelineState>> MakePipeline(Rhi::Device& device,
                                                                         const Rhi::RootSignature& root,
                                                                         Rhi::ShaderCompiler& compiler,
                                                                         const std::filesystem::path& directory,
                                                                         const char* file, Rhi::Format format)
        {
            const auto path = directory / "PostProcess" / file;
            auto vertex = compiler.Compile(path, "VSMain", Rhi::ShaderStage::Vertex);
            auto pixel = compiler.Compile(path, "PSMain", Rhi::ShaderStage::Pixel);
            if (!vertex || !pixel)
            {
                return std::unexpected(E_FAIL); // 詳細はコンパイラのログ
            }
            Rhi::GraphicsPipelineOptions options;
            options.double_sided = true; // フルスクリーンの三角形は、裏表を見ない
            return Rhi::GraphicsPipelineState::Create(device, root, *vertex, *pixel, format, options);
        }
    }

    PostProcessViewState::PostProcessViewState() = default;
    PostProcessViewState::~PostProcessViewState() = default;

    Result<std::unique_ptr<PostProcessViewState>> PostProcessViewState::Create(
        Rhi::Device& device, Rhi::DescriptorHeap& heap, const Rhi::RootSignature& root, Rhi::ShaderCompiler& compiler,
        const std::filesystem::path& shader_directory, Rhi::Format output_format)
    {
        std::unique_ptr<PostProcessViewState> state(new PostProcessViewState());
        state->heap = &heap;
        state->root = &root;
        auto lut = ColorGradingLut::Create(device, heap, root, compiler, shader_directory);
        if (!lut)
        {
            return std::unexpected(lut.error());
        }
        state->lut = std::move(*lut);
        auto uber = MakePipeline(device, root, compiler, shader_directory, "Uber.hlsl", UBER_FORMAT);
        if (!uber)
        {
            return std::unexpected(uber.error());
        }
        state->uber = std::move(*uber);
        auto final_pass = MakePipeline(device, root, compiler, shader_directory, "Final.hlsl", output_format);
        if (!final_pass)
        {
            return std::unexpected(final_pass.error());
        }
        state->final_pass = std::move(*final_pass);
        return state;
    }

    void AddPostProcessPasses(RenderGraph::RenderGraph& graph, const VolumeStack& stack, PostProcessViewState& state,
                              uint32_t width, uint32_t height, float exposure, bool dither,
                              RenderGraph::TextureHandle scene_color, RenderGraph::TextureHandle output)
    {
        state.parameters = MakeColorGradingParameters(stack, state.agx_warned);
        state.width = width;
        state.height = height;
        state.exposure = exposure;
        state.dither = dither;
        state.stack_hash = stack.ComputeHash();
        PostProcessViewState* s = &state;

        AddExposureStub(graph, stack);
        AddDepthOfFieldStub(graph, stack);
        AddMotionBlurStub(graph, stack);
        AddPaniniProjectionStub(graph, stack);
        AddBloomStub(graph, stack);
        AddScreenSpaceLensFlareStub(graph, stack);

        // グラフのリソースを読み書きしない（LUT はグラフの外）ので、消されないようにする。
        graph.AddPass(
            "Color Grading LUT", [](RenderGraph::RenderGraphBuilder& builder) { builder.AllowPassCulling(false); },
            [s](RenderGraph::RenderGraphContext& context) {
                s->lut->Bake(context.GetCommandList(), *s->heap, *s->root, s->parameters, s->stack_hash);
            });

        graph.AddPass(
            "Uber",
            [scene_color, s](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(scene_color);
                s->uber_output =
                    builder.Create("Uber Output", {.width = s->width, .height = s->height, .format = UBER_FORMAT});
                builder.Write(s->uber_output);
            },
            [scene_color, s](RenderGraph::RenderGraphContext& context) {
                UberLensDistortionStub();
                UberChromaticAberrationStub();
                UberBloomCompositeStub();
                UberVignetteStub(); // LUT の適用（トーンマップ込み）の前（D-PP-01）
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*s->heap);
                commands.SetPipeline(*s->root, *s->uber, context.GetTexture(s->uber_output));
                commands.SetViewportAndScissor(s->width, s->height);
                const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values = {
                    context.GetSrvIndex(scene_color), s->lut->GetTexture().GetSrvIndex(),
                    std::bit_cast<uint32_t>(s->exposure * s->parameters.post_exposure_scale)};
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });

        graph.AddPass(
            "Final",
            [output, s](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(s->uber_output);
                builder.Write(output);
            },
            [output, s](RenderGraph::RenderGraphContext& context) {
                FinalFilmGrainStub(); // ディザの前
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*s->heap);
                commands.SetPipeline(*s->root, *s->final_pass, context.GetTexture(output));
                commands.SetViewportAndScissor(s->width, s->height);
                const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values = {
                    context.GetSrvIndex(s->uber_output), s->encode_srgb ? 1u : 0u, s->dither ? 1u : 0u};
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
    }
}
