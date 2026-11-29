#include "pch.h"

#include "RenderPipeline/PostProcess/PaniniProjectionPass.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <span>
#include <utility>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/PostProcess/Overrides/PaniniProjection.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"
#include "RenderPipeline/Volume/VolumeStack.h"
#include "Shaders/PostProcess/PaniniProjection.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    Result<void> CreatePaniniProjectionPipeline(Rhi::Device& device, const Rhi::RootSignature& root,
                                                Rhi::ShaderCompiler& compiler,
                                                const std::filesystem::path& shader_directory,
                                                PostProcessViewState& state)
    {
        auto pipeline = MakeFullscreenPipeline(device, root, compiler, shader_directory, "PaniniProjection.hlsl",
                                               Rhi::Format::Rgba16Float);
        if (!pipeline)
        {
            return std::unexpected(pipeline.error());
        }
        state.panini_projection = std::move(*pipeline);
        return {};
    }

    RenderGraph::TextureHandle AddPaniniProjectionPass(RenderGraph::RenderGraph& graph, const VolumeStack& stack,
                                                       PostProcessViewState& state,
                                                       RenderGraph::TextureHandle scene_color)
    {
        if (!stack.IsActive<PaniniProjection>() || state.width == 0 || state.height == 0)
        {
            return scene_color;
        }
        const PaniniProjection& panini = stack.Get<PaniniProjection>();
        const float distance = panini.distance.value;
        const float2 extents =
            PaniniViewExtents(state.camera_fov_y, static_cast<float>(state.width) / static_cast<float>(state.height));
        const float scale =
            std::lerp(1.0f, std::clamp(PaniniCropScale(extents, distance), 0.0f, 1.0f), panini.crop_to_fit.value);
        PostProcessViewState* s = &state;
        s->panini_input = scene_color;
        s->panini_constants = {std::bit_cast<uint32_t>(extents.x), std::bit_cast<uint32_t>(extents.y),
                               std::bit_cast<uint32_t>(scale), std::bit_cast<uint32_t>(distance)};
        graph.AddPass(
            "Panini Projection",
            [s](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(s->panini_input);
                s->panini_output = builder.Create(
                    "Panini Projection", {.width = s->width, .height = s->height, .format = Rhi::Format::Rgba16Float});
                builder.Write(s->panini_output);
            },
            [s](RenderGraph::RenderGraphContext& context) {
                // PaniniProjection.hlsl の cbuffer。
                Rhi::CommandList& commands = context.GetCommandList();
                Rhi::Texture& target = context.GetTexture(s->panini_output);
                commands.SetDescriptorHeaps(*s->heap);
                commands.SetPipeline(*s->root, *s->panini_projection, target);
                commands.SetViewportAndScissor(s->width, s->height);
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values{};
                values[0] = context.GetSrvIndex(s->panini_input);
                std::ranges::copy(s->panini_constants, values.begin() + 1);
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
        return s->panini_output;
    }
}
