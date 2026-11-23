#include "pch.h"

#include "RenderPipeline/PostProcess/PostProcessPass.h"

#include <array>
#include <cstring>

#include "Core/Log.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/PostProcess/BloomPass.h"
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
        void AddScreenSpaceLensFlareStub(RenderGraph::RenderGraph&, const VolumeStack&)
        {
        } // FR-PP-04
    }

    Result<std::unique_ptr<Rhi::GraphicsPipelineState>> MakeFullscreenPipeline(
        Rhi::Device& device, const Rhi::RootSignature& root, Rhi::ShaderCompiler& compiler,
        const std::filesystem::path& directory, const char* file, Rhi::Format format, const char* pixel_entry)
    {
        const auto path = directory / "PostProcess" / file;
        auto vertex = compiler.Compile(path, "VSMain", Rhi::ShaderStage::Vertex);
        auto pixel = compiler.Compile(path, pixel_entry, Rhi::ShaderStage::Pixel);
        if (!vertex || !pixel)
        {
            return std::unexpected(E_FAIL); // 詳細はコンパイラのログ
        }
        Rhi::GraphicsPipelineOptions options;
        options.double_sided = true; // フルスクリーンの三角形は、裏表を見ない
        return Rhi::GraphicsPipelineState::Create(device, root, *vertex, *pixel, format, options);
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
        auto uber = MakeFullscreenPipeline(device, root, compiler, shader_directory, "Uber.hlsl", UBER_FORMAT);
        if (!uber)
        {
            return std::unexpected(uber.error());
        }
        state->uber = std::move(*uber);
        auto final_pass = MakeFullscreenPipeline(device, root, compiler, shader_directory, "Final.hlsl", output_format);
        if (!final_pass)
        {
            return std::unexpected(final_pass.error());
        }
        state->final_pass = std::move(*final_pass);
        if (auto bloom = CreateBloomPipelines(device, root, compiler, shader_directory, *state); !bloom)
        {
            return std::unexpected(bloom.error());
        }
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
        s->uber_constants = {};
        s->bloom_plan = MakeBloomPlan(stack, width, height);
        FillUberEffects(stack, s->bloom_plan, s->uber_constants);
        s->final_constants = {};
        FillFinalEffects(stack, state.frame, s->final_constants);
        if (state.grain_index == 0)
        {
            s->final_constants.grain_intensity = 0.0f; // Film Grain のテクスチャが無ければ掛けない
        }
        s->final_constants.grain_index = state.grain_index;

        AddExposureStub(graph, stack);
        AddDepthOfFieldStub(graph, stack);
        AddMotionBlurStub(graph, stack);
        AddPaniniProjectionStub(graph, stack);
        AddBloomPasses(graph, stack, state, scene_color);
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
                if (s->bloom_plan.levels > 0)
                {
                    builder.Read(s->bloom_result);
                }
                s->uber_output =
                    builder.Create("Uber Output", {.width = s->width, .height = s->height, .format = UBER_FORMAT});
                builder.Write(s->uber_output);
            },
            [scene_color, s](RenderGraph::RenderGraphContext& context) {
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*s->heap);
                commands.SetPipeline(*s->root, *s->uber, context.GetTexture(s->uber_output));
                commands.SetViewportAndScissor(s->width, s->height);
                UberConstants constants = s->uber_constants;
                constants.scene_color_index = context.GetSrvIndex(scene_color);
                constants.lut_index = s->lut->GetTexture().GetSrvIndex();
                constants.exposure = s->exposure * s->parameters.post_exposure_scale;
                if (s->bloom_plan.levels > 0)
                {
                    constants.bloom_index = context.GetSrvIndex(s->bloom_result);
                }
                constants.dirt_index = s->dirt_index;
                if (s->dirt_index == 0)
                {
                    constants.flags &= ~UBER_FLAG_BLOOM_DIRT; // Dirt のテクスチャが引けなければ掛けない
                }
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values{};
                std::memcpy(values.data(), &constants, sizeof(constants));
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
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*s->heap);
                commands.SetPipeline(*s->root, *s->final_pass, context.GetTexture(output));
                commands.SetViewportAndScissor(s->width, s->height);
                FinalConstants constants = s->final_constants;
                constants.input_index = context.GetSrvIndex(s->uber_output);
                constants.encode_srgb = s->encode_srgb ? 1u : 0u;
                constants.dither = s->dither ? 1u : 0u;
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values{};
                std::memcpy(values.data(), &constants, sizeof(constants));
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
    }
}
