#include "pch.h"
#include "RenderPipeline/PostProcess/ScreenSpaceLensFlarePass.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <string_view>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderPipeline/PostProcess/Overrides/ScreenSpaceLensFlare.h"
#include "RenderPipeline/PostProcess/PostProcessPass.h"
#include "RenderPipeline/Volume/VolumePasses.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        constexpr Rhi::Format LENS_FLARE_FORMAT = Rhi::Format::Rgba16Float;

        // フルスクリーンの三角形を 1 回描く。second が無効なら、露出のバッファの番号を渡す（Streak Prefilter だけが、
        // しきい値を直すのに読む。ルート定数に空きが無いので、使っていない所を借りる）。
        void DrawLensFlare(RenderGraph::RenderGraphContext& context, PostProcessViewState& s,
                           const Rhi::GraphicsPipelineState& pipeline, RenderGraph::TextureHandle target,
                           RenderGraph::TextureHandle source, RenderGraph::TextureHandle second, float mip_level,
                           uint32_t width, uint32_t height)
        {
            Rhi::CommandList& commands = context.GetCommandList();
            commands.SetDescriptorHeaps(*s.heap);
            commands.SetPipeline(*s.root, pipeline, context.GetTexture(target));
            commands.SetViewportAndScissor(width, height);
            LensFlareConstants constants = s.lens_flare_plan.constants;
            constants.source_index = context.GetSrvIndex(source);
            constants.second_index = second.IsValid() ? context.GetSrvIndex(second) : s.exposure_state->GetSrvIndex();
            constants.mip_level = mip_level;
            std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values{};
            std::memcpy(values.data(), &constants, sizeof(constants));
            commands.SetRootConstants(std::span<const uint32_t>(values));
            commands.Draw(3);
        }

        // ストリークの 1 パス。input を読んで、slot の番号の新しいテクスチャへ描く。
        void AddStreakPass(RenderGraph::RenderGraph& graph, const VolumeStack& stack, PostProcessViewState* s,
                           std::string_view name, const Rhi::GraphicsPipelineState* pipeline, uint32_t slot,
                           RenderGraph::TextureHandle input, float mip_level)
        {
            AddVolumePass<ScreenSpaceLensFlare>(
                graph, stack, name,
                [s, slot, input](RenderGraph::RenderGraphBuilder& builder) {
                    builder.Read(input);
                    s->lens_flare_streak[slot] =
                        builder.Create("Lens Flare Streak", {.width = s->lens_flare_plan.width,
                                                             .height = s->lens_flare_plan.height,
                                                             .format = LENS_FLARE_FORMAT});
                    builder.Write(s->lens_flare_streak[slot]);
                },
                [s, pipeline, slot, input, mip_level](RenderGraph::RenderGraphContext& context) {
                    DrawLensFlare(context, *s, *pipeline, s->lens_flare_streak[slot], input, {}, mip_level,
                                  s->lens_flare_plan.width, s->lens_flare_plan.height);
                });
        }
    }

    Result<void> CreateScreenSpaceLensFlarePipelines(Rhi::Device& device, const Rhi::RootSignature& root,
                                                     Rhi::ShaderCompiler& compiler,
                                                     const std::filesystem::path& shader_directory,
                                                     PostProcessViewState& state)
    {
        struct Entry
        {
            const char* name;
            std::unique_ptr<Rhi::GraphicsPipelineState> PostProcessViewState::* member;
        };
        const std::array<Entry, 5> entries{{
            {"PSStreakPrefilter", &PostProcessViewState::lens_flare_streak_prefilter},
            {"PSStreakDownsample", &PostProcessViewState::lens_flare_streak_downsample},
            {"PSStreakUpsample", &PostProcessViewState::lens_flare_streak_upsample},
            {"PSComposition", &PostProcessViewState::lens_flare_composition},
            {"PSWrite", &PostProcessViewState::lens_flare_write},
        }};
        for (const Entry& entry : entries)
        {
            auto pipeline = MakeFullscreenPipeline(device, root, compiler, shader_directory,
                                                   "ScreenSpaceLensFlare.hlsl", LENS_FLARE_FORMAT, entry.name);
            if (!pipeline)
            {
                return std::unexpected(pipeline.error());
            }
            state.*(entry.member) = std::move(*pipeline);
        }
        return {};
    }

    void AddScreenSpaceLensFlarePass(RenderGraph::RenderGraph& graph, const VolumeStack& stack,
                                     PostProcessViewState& state)
    {
        PostProcessViewState* s = &state;
        const LensFlarePlan& plan = s->lens_flare_plan;
        const uint32_t levels = s->bloom_plan.levels;
        if (!plan.active || levels == 0)
        {
            return;
        }
        // フレアの元は、Bloom の引き伸ばしの段（Bloom Mip）。いちばん下の段は引き伸ばしが無いので、縮小の段を読む。
        const uint32_t mip = std::min(plan.bloom_mip, levels - 1);
        const RenderGraph::TextureHandle source = mip + 1 >= levels ? s->bloom_down[levels - 1] : s->bloom_up[mip];

        // ストリーク: 明るい所を取り出し、向きに沿って伸ばしてから、ならす。無効のままなら、重ね合わせで足さない。
        RenderGraph::TextureHandle streak;
        if (plan.streak_iterations > 0)
        {
            uint32_t slot = 0;
            AddStreakPass(graph, stack, s, "Lens Flare Streak Prefilter", s->lens_flare_streak_prefilter.get(), slot,
                          source, 0.0f);
            const uint32_t downsamples = std::min(plan.streak_iterations, LENS_FLARE_MAX_STREAK_DOWNSAMPLES);
            for (uint32_t i = 0; i < downsamples + LENS_FLARE_STREAK_UPSAMPLES; ++i)
            {
                const bool down = i < downsamples;
                const RenderGraph::TextureHandle input =
                    s->lens_flare_streak[slot]; // setup は AddPass の中ですぐ呼ばれる
                ++slot;
                AddStreakPass(graph, stack, s, down ? "Lens Flare Streak Downsample" : "Lens Flare Streak Upsample",
                              down ? s->lens_flare_streak_downsample.get() : s->lens_flare_streak_upsample.get(), slot,
                              input, static_cast<float>(down ? i : i - downsamples));
            }
            streak = s->lens_flare_streak[slot];
        }

        // 重ね合わせ: Bloom の段を、倍率を変えて重ねる。
        AddVolumePass<ScreenSpaceLensFlare>(
            graph, stack, "Screen Space Lens Flare",
            [s, source, streak](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(source);
                if (streak.IsValid())
                {
                    builder.Read(streak);
                }
                s->lens_flare_result = builder.Create("Lens Flare", {.width = s->lens_flare_plan.width,
                                                                     .height = s->lens_flare_plan.height,
                                                                     .format = LENS_FLARE_FORMAT});
                builder.Write(s->lens_flare_result);
            },
            [s, source, streak](RenderGraph::RenderGraphContext& context) {
                DrawLensFlare(context, *s, *s->lens_flare_composition, s->lens_flare_result, source, streak, 0.0f,
                              s->lens_flare_plan.width, s->lens_flare_plan.height);
            });

        // Bloom の結果にフレアを足したものを、Uber が読む Bloom にする。
        // Uber のルート定数は満杯なので、Uber は変えない。
        const RenderGraph::TextureHandle bloom = s->bloom_result;
        AddVolumePass<ScreenSpaceLensFlare>(
            graph, stack, "Lens Flare Write",
            [s, bloom](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(bloom);
                builder.Read(s->lens_flare_result);
                s->lens_flare_output = builder.Create("Bloom With Lens Flare", {.width = s->bloom_plan.base_width,
                                                                                .height = s->bloom_plan.base_height,
                                                                                .format = LENS_FLARE_FORMAT});
                builder.Write(s->lens_flare_output);
            },
            [s, bloom](RenderGraph::RenderGraphContext& context) {
                DrawLensFlare(context, *s, *s->lens_flare_write, s->lens_flare_output, bloom, s->lens_flare_result,
                              0.0f, s->bloom_plan.base_width, s->bloom_plan.base_height);
            });
        s->bloom_result = s->lens_flare_output; // setup は AddPass の中ですぐ呼ばれる
    }
}
