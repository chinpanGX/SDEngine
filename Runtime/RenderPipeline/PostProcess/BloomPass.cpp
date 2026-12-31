#include "pch.h"

#include "RenderPipeline/PostProcess/BloomPass.h"

#include <algorithm>
#include <array>
#include <bit>
#include <string_view>
#include <utility>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderPipeline/PostProcess/Overrides/Bloom.h"
#include "RenderPipeline/PostProcess/Overrides/ScreenSpaceLensFlare.h"
#include "RenderPipeline/PostProcess/PostProcessPass.h"
#include "RenderPipeline/Volume/VolumePasses.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        constexpr Rhi::Format BLOOM_FORMAT = Rhi::Format::Rgba16Float;

        // Bloom のパスを足す。Screen Space Lens Flare は Bloom の段を読んで描くので、Bloom が効いていなくても、
        // フレアが効くなら、フレアのパスとして動かす。どちらも効いていなければ、足さない。
        template <typename Setup, typename Execute>
        void AddBloomVolumePass(RenderGraph::RenderGraph& graph, const VolumeStack& stack, std::string_view name,
                                Setup&& setup, Execute&& execute)
        {
            if (stack.IsActive<Bloom>())
            {
                AddVolumePass<Bloom>(graph, stack, name, std::forward<Setup>(setup), std::forward<Execute>(execute));
            }
            else
            {
                AddVolumePass<ScreenSpaceLensFlare>(graph, stack, name, std::forward<Setup>(setup),
                                                    std::forward<Execute>(execute));
            }
        }

        // 段 level の大きさ（base が段 0。1 段ごとに半分、最小 1）。
        uint32_t LevelSize(uint32_t base, uint32_t level)
        {
            return std::max(1u, base >> level);
        }

        // Bloom.hlsl の cbuffer（スカラーだけ）。
        void DrawBloom(RenderGraph::RenderGraphContext& context, PostProcessViewState& s,
                       const Rhi::GraphicsPipelineState& pipeline, RenderGraph::TextureHandle target,
                       RenderGraph::TextureHandle input, RenderGraph::TextureHandle high, uint32_t width,
                       uint32_t height)
        {
            Rhi::CommandList& commands = context.GetCommandList();
            commands.SetDescriptorHeaps(*s.heap);
            commands.SetPipeline(*s.root, pipeline, context.GetTexture(target));
            commands.SetViewportAndScissor(width, height);
            std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values{};
            values[0] = context.GetSrvIndex(input);
            values[1] = high.IsValid() ? context.GetSrvIndex(high) : 0u;
            values[2] = std::bit_cast<uint32_t>(s.bloom_plan.threshold);
            values[3] = std::bit_cast<uint32_t>(s.bloom_plan.clamp);
            values[4] = std::bit_cast<uint32_t>(s.bloom_plan.scatter);
            values[5] = s.bloom_plan.high_quality ? 1u : 0u;
            values[6] = s.exposure_state->GetSrvIndex(); // Prefilter が、しきい値を Scene Color の尺度に直すのに読む
            commands.SetRootConstants(std::span<const uint32_t>(values));
            commands.Draw(3);
        }
    }

    Result<void> CreateBloomPipelines(Rhi::Device& device, const Rhi::RootSignature& root,
                                      Rhi::ShaderCompiler& compiler, const std::filesystem::path& shader_directory,
                                      PostProcessViewState& state)
    {
        struct Entry
        {
            const char* name;
            std::unique_ptr<Rhi::GraphicsPipelineState> PostProcessViewState::* member;
        };
        const Entry entries[] = {{"PSPrefilter", &PostProcessViewState::bloom_prefilter},
                                 {"PSDownsample", &PostProcessViewState::bloom_downsample},
                                 {"PSUpsample", &PostProcessViewState::bloom_upsample}};
        for (const Entry& entry : entries)
        {
            auto pipeline = MakeFullscreenPipeline(device, root, compiler, shader_directory, "Bloom.hlsl", BLOOM_FORMAT,
                                                   entry.name);
            if (!pipeline)
            {
                return std::unexpected(pipeline.error());
            }
            state.*(entry.member) = std::move(*pipeline);
        }
        return {};
    }

    void AddBloomPasses(RenderGraph::RenderGraph& graph, const VolumeStack& stack, PostProcessViewState& state,
                        RenderGraph::TextureHandle scene_color)
    {
        PostProcessViewState* s = &state;
        const uint32_t levels = std::min(s->bloom_plan.levels, PostProcessViewState::MAX_BLOOM_LEVELS);
        s->bloom_plan.levels = levels;
        if (levels == 0 || (!stack.IsActive<Bloom>() && !stack.IsActive<ScreenSpaceLensFlare>()))
        {
            s->bloom_plan.levels = 0;
            return;
        }
        // 縮小。段 0 は Prefilter（シーンの色から）、以降は 1 つ前の段から。
        for (uint32_t i = 0; i < levels; ++i)
        {
            AddBloomVolumePass(
                graph, stack, i == 0 ? "Bloom Prefilter" : "Bloom Downsample",
                [i, scene_color, s](RenderGraph::RenderGraphBuilder& builder) {
                    builder.Read(i == 0 ? scene_color : s->bloom_down[i - 1]);
                    s->bloom_down[i] = builder.Create("Bloom Down", {.width = LevelSize(s->bloom_plan.base_width, i),
                                                                     .height = LevelSize(s->bloom_plan.base_height, i),
                                                                     .format = BLOOM_FORMAT});
                    builder.Write(s->bloom_down[i]);
                },
                [i, scene_color, s](RenderGraph::RenderGraphContext& context) {
                    DrawBloom(context, *s, i == 0 ? *s->bloom_prefilter : *s->bloom_downsample, s->bloom_down[i],
                              i == 0 ? scene_color : s->bloom_down[i - 1], {}, LevelSize(s->bloom_plan.base_width, i),
                              LevelSize(s->bloom_plan.base_height, i));
                });
        }
        // 引き伸ばし。最後の段から段 0 へ向かう。up[i] = lerp(down[i], 下の段, scatter)。
        s->bloom_result = s->bloom_down[levels - 1];
        for (uint32_t i = levels - 1; i-- > 0;)
        {
            const RenderGraph::TextureHandle lower = s->bloom_result; // 作った時点の値を取っておく
            AddBloomVolumePass(
                graph, stack, "Bloom Upsample",
                [i, lower, s](RenderGraph::RenderGraphBuilder& builder) {
                    builder.Read(lower);
                    builder.Read(s->bloom_down[i]);
                    s->bloom_up[i] = builder.Create("Bloom Up", {.width = LevelSize(s->bloom_plan.base_width, i),
                                                                 .height = LevelSize(s->bloom_plan.base_height, i),
                                                                 .format = BLOOM_FORMAT});
                    builder.Write(s->bloom_up[i]);
                },
                [i, lower, s](RenderGraph::RenderGraphContext& context) {
                    DrawBloom(context, *s, *s->bloom_upsample, s->bloom_up[i], lower, s->bloom_down[i],
                              LevelSize(s->bloom_plan.base_width, i), LevelSize(s->bloom_plan.base_height, i));
                });
            s->bloom_result = s->bloom_up[i]; // setup は AddPass の中ですぐ呼ばれる
        }
    }
}
