#include "pch.h"
#include "RenderPipeline/ScreenSpace/SsrPass.h"

#include <algorithm>
#include <array>
#include <bit>
#include <span>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/GBuffer.h"
#include "RenderPipeline/ScreenSpace/ScreenSpaceReflection.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        Result<std::unique_ptr<Rhi::GraphicsPipelineState>> CreatePipeline(Rhi::Device& device,
                                                                           const Rhi::RootSignature& root,
                                                                           Rhi::ShaderCompiler& compiler,
                                                                           const std::filesystem::path& path,
                                                                           Rhi::Format format, bool additive)
        {
            auto vertex = compiler.Compile(path, "VSMain", Rhi::ShaderStage::Vertex);
            auto pixel = compiler.Compile(path, "PSMain", Rhi::ShaderStage::Pixel);
            if (!vertex || !pixel)
            {
                return std::unexpected(E_FAIL); // 詳細はコンパイラのログ
            }
            Rhi::GraphicsPipelineOptions options;
            options.double_sided = true; // フルスクリーンの三角形は、裏表を見ない
            // アルファ 0 を出すと src + dst になる（加算）。
            options.premultiplied_alpha = additive;
            return Rhi::GraphicsPipelineState::Create(device, root, *vertex, *pixel, format, options);
        }

        // Ssr.hlsl に渡す Volume の値。
        struct SsrSettings
        {
            float max_ray_steps = 0.0f;
            float object_thickness = 0.0f;
            float minimum_smoothness = 0.0f;
            float smoothness_fade_start = 0.0f;
            float screen_edge_fade_distance = 0.0f;
            float reflection_strength = 0.0f;
        };

        // レイをたどる。output のハンドルは setup で決まる。
        struct SsrTraceExecute
        {
            const SsrResources* resources = nullptr; // execute のキャプチャを上限に収めるため、ポインタで持つ
            const SsrInputs* inputs = nullptr;
            SsrSettings settings;
            RenderGraph::TextureHandle history;
            RenderGraph::TextureHandle output;

            void operator()(RenderGraph::RenderGraphContext& context) const
            {
                const SsrInputs& in = *this->inputs;
                auto& commands = context.GetCommandList();
                Rhi::Texture& target = context.GetTexture(this->output);
                // 作ったばかりの RT は、最初に Clear か Discard をしないと Draw できない。全画面を上書きする。
                commands.ClearRenderTarget(target, {0.0f, 0.0f, 0.0f, 0.0f});
                commands.SetDescriptorHeaps(*this->resources->heap);
                commands.SetPipeline(*this->resources->root, *this->resources->trace, target);
                commands.SetViewportAndScissor(in.width, in.height);
                // Ssr.hlsl の冒頭の並び。
                const uint32_t level_count = std::min(in.pyramid.level_count, SSR_MAX_PYRAMID_LEVELS);
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants{};
                constants[0] = in.ring_index;
                constants[1] = in.frame_offset;
                constants[2] = context.GetSrvIndex(in.gbuffer2);
                constants[3] = context.GetTexture(in.depth).GetStencilSrvIndex();
                constants[4] = context.GetSrvIndex(this->history);
                constants[5] = in.toon_receive ? 1u : 0u;
                constants[6] = in.width;
                constants[7] = in.height;
                constants[8] = level_count;
                for (uint32_t level = 0; level < level_count; ++level)
                {
                    constants[9 + level] = context.GetSrvIndex(in.pyramid.levels[level].texture);
                }
                constants[14] = std::bit_cast<uint32_t>(this->settings.max_ray_steps);
                constants[15] = std::bit_cast<uint32_t>(this->settings.object_thickness);
                constants[16] = std::bit_cast<uint32_t>(this->settings.minimum_smoothness);
                constants[17] = std::bit_cast<uint32_t>(this->settings.smoothness_fade_start);
                constants[18] = std::bit_cast<uint32_t>(this->settings.screen_edge_fade_distance);
                constants[19] = std::bit_cast<uint32_t>(TOON_SCREEN_SPACE_SMOOTHNESS);
                commands.SetRootConstants(std::span<const uint32_t>(constants));
                commands.Draw(3);
            }
        };

        // Scene Color に加算する。
        struct SsrCompositeExecute
        {
            const SsrResources* resources = nullptr; // execute のキャプチャを上限に収めるため、ポインタで持つ
            const SsrInputs* inputs = nullptr;
            float reflection_strength = 0.0f;
            RenderGraph::TextureHandle ssr;

            void operator()(RenderGraph::RenderGraphContext& context) const
            {
                const SsrInputs& in = *this->inputs;
                auto& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*this->resources->heap);
                commands.SetPipeline(*this->resources->root, *this->resources->composite,
                                     context.GetTexture(in.scene_color));
                commands.SetViewportAndScissor(in.width, in.height);
                // SsrComposite.hlsl の冒頭の並び。
                const Rhi::Texture& depth = context.GetTexture(in.depth);
                const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants = {
                    in.ring_index,
                    in.frame_offset,
                    context.GetSrvIndex(this->ssr),
                    context.GetSrvIndex(in.gbuffer0),
                    context.GetSrvIndex(in.gbuffer1),
                    context.GetSrvIndex(in.gbuffer2),
                    depth.GetSrvIndex(),
                    depth.GetStencilSrvIndex(),
                    in.ambient_occlusion.IsValid() ? context.GetSrvIndex(in.ambient_occlusion) : 0xFFFFFFFFu,
                    in.prefilter_index,
                    in.dfg_index,
                    in.probe_index,
                    std::bit_cast<uint32_t>(in.reflection_intensity),
                    std::bit_cast<uint32_t>(this->reflection_strength),
                    std::bit_cast<uint32_t>(TOON_SCREEN_SPACE_SMOOTHNESS)};
                commands.SetRootConstants(std::span<const uint32_t>(constants));
                commands.Draw(3);
            }
        };

        // Scene Color を履歴へ写す。
        struct SsrHistoryCopyExecute
        {
            const SsrResources* resources = nullptr;
            RenderGraph::TextureHandle scene_color;
            RenderGraph::TextureHandle target;
            uint32_t ring_index = 0;
            uint32_t frame_offset = 0;

            void operator()(RenderGraph::RenderGraphContext& context) const
            {
                auto& commands = context.GetCommandList();
                Rhi::Texture& texture = context.GetTexture(this->target);
                commands.SetDescriptorHeaps(*this->resources->heap);
                // 作ったばかりの RT は Clear か Discard をしないと Draw できない（Debug Layer の ID
                // 1422）。全画面を上書きする。
                commands.ClearRenderTarget(texture, {0.0f, 0.0f, 0.0f, 0.0f});
                commands.SetPipeline(*this->resources->root, *this->resources->history_copy, texture);
                commands.SetViewportAndScissor(texture.GetWidth(), texture.GetHeight());
                // SsrHistoryCopy.hlsl の冒頭の並び。
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants{};
                constants[0] = this->ring_index;
                constants[1] = this->frame_offset;
                constants[2] = context.GetSrvIndex(this->scene_color);
                commands.SetRootConstants(std::span<const uint32_t>(constants));
                commands.Draw(3);
            }
        };
    }

    Result<std::unique_ptr<Rhi::GraphicsPipelineState>> CreateSsrHistoryCopyPipeline(
        Rhi::Device& device, const Rhi::RootSignature& root, Rhi::ShaderCompiler& compiler,
        const std::filesystem::path& shader_directory)
    {
        return CreatePipeline(device, root, compiler, shader_directory / "ScreenSpace" / "SsrHistoryCopy.hlsl",
                              Rhi::Format::Rgba16Float, false);
    }

    void AddSsrHistoryCopyPass(RenderGraph::RenderGraph& graph, const SsrResources& resources,
                               RenderGraph::TextureHandle scene_color, Rhi::Texture& target, uint32_t ring_index,
                               uint32_t frame_offset)
    {
        const RenderGraph::TextureHandle history =
            graph.ImportTexture("SSR History Copy", {.width = target.GetWidth(),
                                                     .height = target.GetHeight(),
                                                     .format = target.GetFormat(),
                                                     .initial_state = Rhi::ResourceState::RenderTarget,
                                                     .final_state = Rhi::ResourceState::RenderTarget});
        graph.SetImportedTexture(history, target);
        graph.AddPass(
            "SSR History Copy",
            [scene_color, history](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(scene_color);
                builder.Write(history);
            },
            SsrHistoryCopyExecute{&resources, scene_color, history, ring_index, frame_offset});
    }

    Result<std::unique_ptr<Rhi::GraphicsPipelineState>> CreateSsrPipeline(Rhi::Device& device,
                                                                          const Rhi::RootSignature& root,
                                                                          Rhi::ShaderCompiler& compiler,
                                                                          const std::filesystem::path& shader_directory)
    {
        return CreatePipeline(device, root, compiler, shader_directory / "ScreenSpace" / "Ssr.hlsl",
                              Rhi::Format::Rgba16Float, false);
    }

    Result<std::unique_ptr<Rhi::GraphicsPipelineState>> CreateSsrCompositePipeline(
        Rhi::Device& device, const Rhi::RootSignature& root, Rhi::ShaderCompiler& compiler,
        const std::filesystem::path& shader_directory)
    {
        return CreatePipeline(device, root, compiler, shader_directory / "ScreenSpace" / "SsrComposite.hlsl",
                              SCENE_COLOR_FORMAT, true);
    }

    RenderGraph::TextureHandle AddSsrPasses(RenderGraph::RenderGraph& graph, const SsrResources& resources,
                                            const SsrInputs& inputs, const ScreenSpaceReflection& settings)
    {
        Rhi::Texture& history_texture = *inputs.history;
        const RenderGraph::TextureHandle history =
            graph.ImportTexture("SSR History", {.width = history_texture.GetWidth(),
                                                .height = history_texture.GetHeight(),
                                                .format = history_texture.GetFormat(),
                                                .initial_state = Rhi::ResourceState::RenderTarget,
                                                .final_state = Rhi::ResourceState::RenderTarget});
        graph.SetImportedTexture(history, history_texture);

        // AddPass は setup を呼んでから execute を受け取るので、setup が作ったハンドルを execute に書き込める。
        SsrTraceExecute trace{&resources,
                              &inputs,
                              {.max_ray_steps = settings.max_ray_steps.value,
                               .object_thickness = settings.object_thickness.value,
                               .minimum_smoothness = settings.minimum_smoothness.value,
                               .smoothness_fade_start = settings.smoothness_fade_start.value,
                               .screen_edge_fade_distance = settings.screen_edge_fade_distance.value,
                               .reflection_strength = settings.reflection_strength.value},
                              history,
                              {}};
        RenderGraph::TextureHandle output;
        graph.AddPass(
            "SSR",
            [&trace, &output, &inputs, history](RenderGraph::RenderGraphBuilder& builder) {
                const uint32_t level_count = std::min(inputs.pyramid.level_count, SSR_MAX_PYRAMID_LEVELS);
                for (uint32_t level = 0; level < level_count; ++level)
                {
                    builder.Read(inputs.pyramid.levels[level].texture);
                }
                builder.Read(inputs.gbuffer2);
                builder.Read(inputs.depth);
                builder.Read(history);
                output = builder.Create(
                    "SSR",
                    {.width = inputs.width,
                     .height = inputs.height,
                     .format = Rhi::Format::Rgba16Float,
                     .clear_color = {0.0f, 0.0f, 0.0f, 0.0f}}); // execute の Clear と同じ値（Debug Layer の ID 820）
                builder.Write(output);
                trace.output = output;
            },
            std::move(trace));

        graph.AddPass(
            "SSR Composite",
            [&inputs, output](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(output);
                builder.Read(inputs.gbuffer0);
                builder.Read(inputs.gbuffer1);
                builder.Read(inputs.gbuffer2);
                builder.Read(inputs.depth);
                if (inputs.ambient_occlusion.IsValid())
                {
                    builder.Read(inputs.ambient_occlusion);
                }
                builder.Write(inputs.scene_color);
            },
            SsrCompositeExecute{&resources, &inputs, settings.reflection_strength.value, output});
        return output;
    }
}
