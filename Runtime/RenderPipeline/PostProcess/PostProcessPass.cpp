#include "pch.h"

#include "RenderPipeline/PostProcess/PostProcessPass.h"

#include <array>
#include <bit>
#include <span>
#include <string_view>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/PostProcess/BloomPass.h"
#include "RenderPipeline/PostProcess/DepthOfFieldPasses.h"
#include "RenderPipeline/PostProcess/FinalPass.h"
#include "RenderPipeline/PostProcess/MotionBlurPass.h"
#include "RenderPipeline/PostProcess/Overrides/ExposureOverride.h"
#include "RenderPipeline/PostProcess/PaniniProjectionPass.h"
#include "RenderPipeline/PostProcess/ScreenSpaceLensFlarePass.h"
#include "RenderPipeline/PostProcess/UberPass.h"
#include "RenderPipeline/Volume/VolumeStack.h"
#include "RenderPipeline/PostProcess/Overrides/Tonemapping.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        // 背景の色から、Uber が掛ける露出の比を先に抜くパス。Exposure Adapt のあと、Scene Color を読む最初のパスの
        // 前に足す（TAA の履歴、DoF、Bloom が、直したあとの値を読む）。
        void AddBackgroundExposurePass(RenderGraph::RenderGraph& graph, PostProcessViewState& state,
                                       RenderGraph::TextureHandle scene_color, uint32_t width, uint32_t height)
        {
            PostProcessViewState* s = &state;
            graph.AddPass(
                "Background Exposure",
                [s, scene_color](RenderGraph::RenderGraphBuilder& builder) {
                    builder.Read(s->background_depth);
                    builder.Write(scene_color);
                },
                [s, scene_color, width, height](RenderGraph::RenderGraphContext& context) {
                    Rhi::CommandList& commands = context.GetCommandList();
                    commands.SetDescriptorHeaps(*s->heap);
                    commands.SetPipeline(*s->root, *s->background_exposure, context.GetTexture(scene_color));
                    commands.SetViewportAndScissor(width, height);
                    std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values{};
                    values[0] = context.GetSrvIndex(s->background_depth);
                    values[1] = s->exposure_state->GetSrvIndex();
                    values[2] = std::bit_cast<uint32_t>(s->background_color[0]);
                    values[3] = std::bit_cast<uint32_t>(s->background_color[1]);
                    values[4] = std::bit_cast<uint32_t>(s->background_color[2]);
                    commands.SetRootConstants(std::span<const uint32_t>(values));
                    commands.Draw(3);
                });
        }
    }

    void AddPostProcessPasses(RenderGraph::RenderGraph& graph, const VolumeStack& stack, PostProcessViewState& state,
                              uint32_t width, uint32_t height, float camera_ev100, bool dither,
                              RenderGraph::TextureHandle scene_color)
    {
        state.parameters = MakeColorGradingParameters(stack);
        state.width = width;
        state.height = height;
        state.camera_ev100 = camera_ev100;
        state.dither = dither;
        state.stack_hash = stack.ComputeHash();
        PostProcessViewState* s = &state;
        s->uber_constants = {};
        s->bloom_plan = MakeBloomPlan(stack, width, height);
        s->lens_flare_plan = MakeLensFlarePlan(stack, s->bloom_plan, width, height);
        FillUberEffects(stack, s->bloom_plan, s->uber_constants);
        s->final_constants = {};
        FillFinalEffects(stack, state.frame, s->final_constants);
        FillOutputConstants(stack, s->final_constants);
        if (state.grain_index == 0)
        {
            s->final_constants.grain_intensity = 0.0f; // Film Grain のテクスチャが無ければ掛けない
        }
        s->final_constants.grain_index = state.grain_index;

        // アップスケールするときは、パス 14 までの Scene Color は内部解像度。
        const bool upscaling =
            state.upscaler != nullptr && state.upscale_input_width != 0 && state.taa_inputs.history != nullptr;
        const uint32_t scene_width = upscaling ? state.upscale_input_width : width;
        const uint32_t scene_height = upscaling ? state.upscale_input_height : height;
        const ExposureSettings exposure_settings = MakeExposureSettings(
            stack, camera_ev100, state.delta_seconds, state.parameters.post_exposure_scale, state.exposure_warned);
        AddExposurePasses(graph, *state.exposure_state, *state.heap, *state.root, exposure_settings, scene_width,
                          scene_height, scene_color,
                          state.fill_background ? state.background_depth : RenderGraph::TextureHandle{});
        // Fixed と Physical Camera は、照明の前に露出を書くので、比がいつも 1。直す分が無い。
        if (state.fill_background && exposure_settings.mode == static_cast<int32_t>(ExposureMode::Automatic))
        {
            AddBackgroundExposurePass(graph, state, scene_color, scene_width, scene_height);
        }
        // TAA。Exposure の計測のあと、DoF の前。以降は TAA の出力を Scene Color として読む。
        // アップスケールするときは、TAA の代わりにアップスケーラが出力の大きさにする（FR-RND-08）。
        if (upscaling)
        {
            scene_color = state.upscaler->AddUpscalePass(graph, state,
                                                         {.scene_color = scene_color,
                                                          .depth = state.taa_inputs.depth,
                                                          .motion_vectors = state.taa_inputs.motion_vectors,
                                                          .history = state.taa_inputs.history,
                                                          .input_width = scene_width,
                                                          .input_height = scene_height,
                                                          .jitter = state.upscale_jitter,
                                                          .frame_influence = state.taa_inputs.frame_influence});
        }
        else if (state.taa_inputs.history != nullptr)
        {
            state.taa_inputs.scene_color = scene_color;
            scene_color = AddTemporalAntiAliasingPass(graph, state, state.taa_inputs);
        }
        // shortcut: DoF と Motion Blur は深度と MV を出力の大きさとみなすので、アップスケール中は掛けない。
        // 内部解像度の深度と MV を読めるようにしたら掛ける。
        if (!upscaling)
        {
            scene_color = AddDepthOfFieldPasses(graph, stack, state, scene_color);
            scene_color = AddMotionBlurPass(graph, stack, state, scene_color);
        }
        scene_color = AddPaniniProjectionPass(graph, stack, state, scene_color);
        AddBloomPasses(graph, stack, state, scene_color);
        AddScreenSpaceLensFlarePass(graph, stack, state);
        const bool lookup_active =
            state.lookup_index != 0 && state.lookup_size >= 2 && state.lookup_contribution > 0.0f;

        // LUT は、VolumeStack のハッシュが変わったフレームだけ焼く。変わらないフレームはパスを足さず、
        // Uber は前に焼いた LUT を読む。
        AddColorGradingLutPass(graph, *state.lut, *state.heap, *state.root, state.parameters, state.stack_hash);
        AddUberPass(graph, state, scene_color);

        // Color Lookup。Uber のあと、sRGB のガンマ空間で引く。
        if (lookup_active)
        {
            graph.AddPass(
                "Color Lookup",
                [s](RenderGraph::RenderGraphBuilder& builder) {
                    builder.Read(s->uber_output);
                    s->lookup_output = builder.Create(
                        "Color Lookup Output", {.width = s->width, .height = s->height, .format = UBER_OUTPUT_FORMAT});
                    builder.Write(s->lookup_output);
                    s->final_input = s->lookup_output;
                },
                [s](RenderGraph::RenderGraphContext& context) {
                    Rhi::CommandList& commands = context.GetCommandList();
                    commands.SetDescriptorHeaps(*s->heap);
                    commands.SetPipeline(*s->root, *s->color_lookup, context.GetTexture(s->lookup_output));
                    commands.SetViewportAndScissor(s->width, s->height);
                    const uint32_t contribution = std::bit_cast<uint32_t>(s->lookup_contribution);
                    std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values{};
                    values[0] = context.GetSrvIndex(s->uber_output);
                    values[1] = s->lookup_index;
                    values[2] = s->lookup_size;
                    values[3] = contribution;
                    commands.SetRootConstants(std::span<const uint32_t>(values));
                    commands.Draw(3);
                });
        }
    }

    void FillOutputConstants(const VolumeStack& stack, FinalConstants& constants)
    {
        // HDR 出力の Paper White と範囲。SDR の符号化のときは、Final が読まない。
        const Tonemapping& tonemapping = stack.Get<Tonemapping>();
        constants.paper_white = tonemapping.paper_white.value;
        constants.min_nits = tonemapping.min_nits.value;
        constants.max_nits = tonemapping.max_nits.value;
    }

    namespace
    {
        // 効果を掛ける順。AddPostProcessPasses のパスの順、Uber.hlsl、ColorGradingLut.hlsl（LUT の中の順）、
        // Final.hlsl の順を写したもの。どれかの順を変えたら、この表も同じに直す。
        constexpr std::array<std::string_view, 30> EXECUTION_ORDER = {
            "DepthOfField",
            "MotionBlur",
            "PaniniProjection",
            "Bloom",
            "ScreenSpaceLensFlare",
            "LensDistortion",
            "ChromaticAberration",
            "Bloom",
            "Vignette",
            "ColorAdjustments.postExposure",
            "WhiteBalance",
            "ColorAdjustments.contrast",
            "ColorAdjustments.colorFilter",
            "SplitToning",
            "ChannelMixer",
            "ShadowsMidtonesHighlights",
            "LiftGammaGain",
            "ColorAdjustments.hueShift",
            "ColorCurves.hueVsHue",
            "ColorCurves.hueVsSat",
            "ColorCurves.satVsSat",
            "ColorCurves.lumVsSat",
            "ColorAdjustments.saturation",
            "ColorCurves.master",
            "ColorCurves.red",
            "ColorCurves.green",
            "ColorCurves.blue",
            "Tonemapping",
            "ColorLookup",
            "FilmGrain",
        };
    }

    std::vector<std::string> PostProcessPass::GetExecutionOrder()
    {
        return {EXECUTION_ORDER.begin(), EXECUTION_ORDER.end()};
    }
}
