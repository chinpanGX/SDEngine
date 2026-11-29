#include "pch.h"

#include "RenderPipeline/PostProcess/MotionBlurPass.h"

#include <algorithm>
#include <array>
#include <bit>
#include <span>
#include <utility>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/PostProcess/Overrides/MotionBlur.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    static_assert(std::tuple_size_v<decltype(PostProcessViewState::motion_blur_constants)> <=
                  Rhi::RootSignature::CONSTANT_COUNT);

    Result<void> CreateMotionBlurPipeline(Rhi::Device& device, const Rhi::RootSignature& root,
                                          Rhi::ShaderCompiler& compiler, const std::filesystem::path& shader_directory,
                                          PostProcessViewState& state)
    {
        auto pipeline = MakeFullscreenPipeline(device, root, compiler, shader_directory, "MotionBlur.hlsl",
                                               Rhi::Format::Rgba16Float);
        if (!pipeline)
        {
            return std::unexpected(pipeline.error());
        }
        state.motion_blur = std::move(*pipeline);
        return {};
    }

    RenderGraph::TextureHandle AddMotionBlurPass(RenderGraph::RenderGraph& graph, const VolumeStack& stack,
                                                 PostProcessViewState& state, RenderGraph::TextureHandle scene_color)
    {
        if (!stack.IsActive<MotionBlur>() || !state.background_depth.IsValid())
        {
            return scene_color;
        }
        const MotionBlur& blur = stack.Get<MotionBlur>();
        PostProcessViewState* s = &state;
        s->motion_blur_input = scene_color;
        s->motion_blur_depth = state.background_depth;
        s->motion_blur_motion = {};
        if (blur.mode.value == MotionBlurMode::CameraAndObjects && state.taa_inputs.motion_vectors.IsValid())
        {
            s->motion_blur_motion = state.taa_inputs.motion_vectors;
        }
        // MotionBlur.hlsl の cbuffer。先頭の 16 は行列（行ごと）、16〜18 は execute が入れる SRV の番号。
        std::array<uint32_t, 24>& constants = s->motion_blur_constants;
        constants = {};
        for (uint32_t row = 0; row < 4; ++row)
        {
            for (uint32_t column = 0; column < 4; ++column)
            {
                constants[row * 4 + column] = std::bit_cast<uint32_t>(state.camera_reprojection.m[row][column]);
            }
        }
        constants[19] = state.width;
        constants[20] = state.height;
        constants[21] = 2u + static_cast<uint32_t>(blur.quality.value); // Low 2、Medium 3、High 4
        constants[22] = std::bit_cast<uint32_t>(blur.intensity.value);
        constants[23] = std::bit_cast<uint32_t>(blur.clamp.value);
        graph.AddPass(
            "Motion Blur",
            [s](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(s->motion_blur_input);
                builder.Read(s->motion_blur_depth);
                if (s->motion_blur_motion.IsValid())
                {
                    builder.Read(s->motion_blur_motion);
                }
                s->motion_blur_output = builder.Create(
                    "Motion Blur", {.width = s->width, .height = s->height, .format = Rhi::Format::Rgba16Float});
                builder.Write(s->motion_blur_output);
            },
            [s](RenderGraph::RenderGraphContext& context) {
                Rhi::CommandList& commands = context.GetCommandList();
                Rhi::Texture& target = context.GetTexture(s->motion_blur_output);
                commands.SetDescriptorHeaps(*s->heap);
                commands.SetPipeline(*s->root, *s->motion_blur, target);
                commands.SetViewportAndScissor(s->width, s->height);
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values{};
                std::ranges::copy(s->motion_blur_constants, values.begin());
                values[16] = context.GetSrvIndex(s->motion_blur_input);
                values[17] = context.GetSrvIndex(s->motion_blur_depth);
                values[18] = s->motion_blur_motion.IsValid() ? context.GetSrvIndex(s->motion_blur_motion) : 0u;
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
        return s->motion_blur_output;
    }
}
