#include "pch.h"

#include "RenderPipeline/PostProcess/DepthOfFieldPasses.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <numbers>
#include <span>
#include <utility>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/PostProcess/Overrides/DepthOfField.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        constexpr Rhi::Format DOF_FORMAT = Rhi::Format::Rgba16Float;
        // ボケの半径の上限。半分の解像度で 14 px、かつ画面の高さの 5% まで。
        // Unity の Bokeh と同じ項目の値で、同じ大きさのぼけにするための値。
        constexpr float BOKEH_RADIUS_IN_PIXELS = 14.0f;
        constexpr float BOKEH_MAX_RADIUS = 0.05f;

        Result<void> MakePipeline(Rhi::Device& device, const Rhi::RootSignature& root, Rhi::ShaderCompiler& compiler,
                                  const std::filesystem::path& directory, const char* file, const char* entry,
                                  std::unique_ptr<Rhi::GraphicsPipelineState>& out)
        {
            auto pipeline = MakeFullscreenPipeline(device, root, compiler, directory, file, DOF_FORMAT, entry);
            if (!pipeline)
            {
                return std::unexpected(pipeline.error());
            }
            out = std::move(*pipeline);
            return {};
        }

        // 段を 1 つ足す。s->dof_stages[index] の入力、大きさ、PSO は呼ぶ前に入れておく。出力はその output に入る。
        void AddStage(RenderGraph::RenderGraph& graph, PostProcessViewState* s, const char* name, uint32_t index)
        {
            graph.AddPass(
                name,
                [s, index, name](RenderGraph::RenderGraphBuilder& builder) {
                    DepthOfFieldStage& stage = s->dof_stages[index];
                    builder.Read(stage.source);
                    builder.Read(s->dof_depth);
                    if (stage.blur.IsValid())
                    {
                        builder.Read(stage.blur);
                    }
                    stage.output =
                        builder.Create(name, {.width = stage.width, .height = stage.height, .format = DOF_FORMAT});
                    builder.Write(stage.output);
                },
                [s, index](RenderGraph::RenderGraphContext& context) {
                    // DepthOfFieldGaussian.hlsl と DepthOfFieldBokeh.hlsl の cbuffer（先頭の 5 つは段ごと）。
                    const DepthOfFieldStage& stage = s->dof_stages[index];
                    Rhi::CommandList& commands = context.GetCommandList();
                    Rhi::Texture& target = context.GetTexture(stage.output);
                    commands.SetDescriptorHeaps(*s->heap);
                    commands.SetPipeline(*s->root, *stage.pipeline, target);
                    commands.SetViewportAndScissor(stage.width, stage.height);
                    std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values{};
                    std::ranges::copy(s->dof_constants, values.begin());
                    values[0] = context.GetSrvIndex(stage.source);
                    values[1] = context.GetSrvIndex(s->dof_depth);
                    values[2] = stage.blur.IsValid() ? context.GetSrvIndex(stage.blur) : 0u;
                    values[3] = stage.source_width;
                    values[4] = stage.source_height;
                    commands.SetRootConstants(std::span<const uint32_t>(values));
                    commands.Draw(3);
                });
        }
    }

    static_assert(std::tuple_size_v<decltype(PostProcessViewState::dof_constants)> <=
                  Rhi::RootSignature::CONSTANT_COUNT);

    Result<void> CreateDepthOfFieldPipelines(Rhi::Device& device, const Rhi::RootSignature& root,
                                             Rhi::ShaderCompiler& compiler,
                                             const std::filesystem::path& shader_directory, PostProcessViewState& state)
    {
        struct Entry
        {
            const char* file;
            const char* entry;
            std::unique_ptr<Rhi::GraphicsPipelineState>* out;
        };
        const std::array<Entry, 8> entries = {{
            {"DepthOfFieldGaussian.hlsl", "PrefilterPS", &state.dof_gaussian_prefilter},
            {"DepthOfFieldGaussian.hlsl", "BlurHorizontalPS", &state.dof_gaussian_blur_horizontal},
            {"DepthOfFieldGaussian.hlsl", "BlurVerticalPS", &state.dof_gaussian_blur_vertical},
            {"DepthOfFieldGaussian.hlsl", "CompositePS", &state.dof_gaussian_composite},
            {"DepthOfFieldBokeh.hlsl", "PrefilterPS", &state.dof_bokeh_prefilter},
            {"DepthOfFieldBokeh.hlsl", "BlurPS", &state.dof_bokeh_blur},
            {"DepthOfFieldBokeh.hlsl", "PostfilterPS", &state.dof_bokeh_postfilter},
            {"DepthOfFieldBokeh.hlsl", "CompositePS", &state.dof_bokeh_composite},
        }};
        for (const Entry& entry : entries)
        {
            if (auto made = MakePipeline(device, root, compiler, shader_directory, entry.file, entry.entry, *entry.out);
                !made)
            {
                return made;
            }
        }
        return {};
    }

    RenderGraph::TextureHandle AddDepthOfFieldPasses(RenderGraph::RenderGraph& graph, const VolumeStack& stack,
                                                     PostProcessViewState& state,
                                                     RenderGraph::TextureHandle scene_color)
    {
        if (!stack.IsActive<DepthOfField>() || !state.background_depth.IsValid() || state.width == 0 ||
            state.height == 0)
        {
            return scene_color;
        }
        const DepthOfField& dof = stack.Get<DepthOfField>();
        const bool bokeh = dof.mode.value == DepthOfFieldMode::Bokeh;
        const uint32_t half_width = std::max(1u, (state.width + 1) / 2);
        const uint32_t half_height = std::max(1u, (state.height + 1) / 2);

        PostProcessViewState* s = &state;
        s->dof_depth = state.background_depth;
        s->dof_constants = {};
        const auto put = [s](size_t index, float value) { s->dof_constants[index] = std::bit_cast<uint32_t>(value); };
        put(5, state.camera_near);
        put(6, state.camera_far);
        std::array<Rhi::GraphicsPipelineState*, 4> pipelines{};
        std::array<const char*, 4> names{};
        if (bokeh)
        {
            // 薄レンズの式: 焦点距離 F、有効口径 A = F / F 値、ピントの距離 P のとき、距離 z の点のぼけの直径は
            // A * F / (P - F) * (z - P) / z。z によらない前の部分を、ここで求める。
            // 口径は mm のまま使い、ぼけが 1 mm のときに上限の半径になるようにする。
            // Unity の Bokeh と同じ項目の値で、同じ大きさのぼけにするための単位。
            const float focal_length_m = dof.focal_length.value / 1000.0f;
            const float aperture_mm = dof.focal_length.value / dof.aperture.value;
            const float focus = dof.focus_distance.value;
            put(7, focus);
            put(8, aperture_mm * focal_length_m / std::max(focus - focal_length_m, 1e-6f));
            put(9, std::min(BOKEH_MAX_RADIUS, BOKEH_RADIUS_IN_PIXELS / static_cast<float>(half_height)));
            put(10, static_cast<float>(state.height) / static_cast<float>(state.width));
            put(11, std::round(dof.blade_count.value));
            put(12, 1.0f - dof.blade_curvature.value);
            put(13, dof.blade_rotation.value * std::numbers::pi_v<float> / 180.0f);
            pipelines = {s->dof_bokeh_prefilter.get(), s->dof_bokeh_blur.get(), s->dof_bokeh_postfilter.get(),
                         s->dof_bokeh_composite.get()};
            names = {"Depth Of Field Bokeh Prefilter", "Depth Of Field Bokeh Blur", "Depth Of Field Bokeh Postfilter",
                     "Depth Of Field Bokeh Composite"};
        }
        else
        {
            const float start = dof.gaussian_start.value;
            put(7, start);
            put(8, std::max(start, dof.gaussian_end.value));
            put(9, dof.gaussian_max_radius.value);
            s->dof_constants[10] = dof.high_quality_sampling.value ? 1u : 0u;
            pipelines = {s->dof_gaussian_prefilter.get(), s->dof_gaussian_blur_horizontal.get(),
                         s->dof_gaussian_blur_vertical.get(), s->dof_gaussian_composite.get()};
            names = {"Depth Of Field Gaussian Prefilter", "Depth Of Field Gaussian Blur Horizontal",
                     "Depth Of Field Gaussian Blur Vertical", "Depth Of Field Gaussian Composite"};
        }

        // 0〜2 は半分の解像度（0 が scene_color を読み、1 と 2 は前の段を読む）。3 は元の解像度で混ぜる。
        for (uint32_t index = 0; index < 4; ++index)
        {
            DepthOfFieldStage& stage = s->dof_stages[index];
            const bool reads_scene = index == 0 || index == 3;
            stage.source = reads_scene ? scene_color : s->dof_stages[index - 1].output;
            stage.blur = index == 3 ? s->dof_stages[2].output : RenderGraph::TextureHandle{};
            stage.source_width = reads_scene ? state.width : half_width;
            stage.source_height = reads_scene ? state.height : half_height;
            stage.width = index == 3 ? state.width : half_width;
            stage.height = index == 3 ? state.height : half_height;
            stage.pipeline = pipelines[index];
            AddStage(graph, s, names[index], index);
        }
        return s->dof_stages[3].output;
    }
}
