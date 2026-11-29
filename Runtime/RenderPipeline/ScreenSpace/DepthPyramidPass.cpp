#include "pch.h"
#include "RenderPipeline/ScreenSpace/DepthPyramidPass.h"

#include <algorithm>
#include <array>
#include <string_view>
#include <span>

#include "Core/Assert.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderPipeline/ScreenSpace/ScreenSpaceAmbientOcclusion.h"
#include "RenderPipeline/ScreenSpace/ScreenSpaceReflection.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        // パスとテクスチャの名前。std::format で毎フレーム作らないように表にする。
        constexpr std::array<std::string_view, DepthPyramid::MAX_LEVELS> LEVEL_NAMES{
            "Depth Pyramid 0",  "Depth Pyramid 1",  "Depth Pyramid 2",  "Depth Pyramid 3",
            "Depth Pyramid 4",  "Depth Pyramid 5",  "Depth Pyramid 6",  "Depth Pyramid 7",
            "Depth Pyramid 8",  "Depth Pyramid 9",  "Depth Pyramid 10", "Depth Pyramid 11",
            "Depth Pyramid 12", "Depth Pyramid 13", "Depth Pyramid 14", "Depth Pyramid 15",
        };

        // 1 段を描く execute。target のハンドルは setup で決まる。
        struct DepthPyramidExecute
        {
            DepthPyramidResources resources;
            DepthPyramidLevel source;
            DepthPyramidLevel target;

            void operator()(RenderGraph::RenderGraphContext& context) const
            {
                auto& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*this->resources.heap);
                commands.SetPipeline(*this->resources.root, *this->resources.pipeline,
                                     context.GetTexture(this->target.texture));
                commands.SetViewportAndScissor(this->target.width, this->target.height);
                // 0 入力の SRV  1-2 入力の大きさ（範囲の外を読まないように切る）
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants{};
                constants[0] = context.GetSrvIndex(this->source.texture);
                constants[1] = this->source.width;
                constants[2] = this->source.height;
                commands.SetRootConstants(std::span<const uint32_t>(constants));
                commands.Draw(3);
            }
        };
    }

    Result<std::unique_ptr<Rhi::GraphicsPipelineState>> CreateDepthPyramidPipeline(
        Rhi::Device& device, const Rhi::RootSignature& root, Rhi::ShaderCompiler& compiler,
        const std::filesystem::path& shader_directory)
    {
        const auto path = shader_directory / "ScreenSpace" / "DepthPyramid.hlsl";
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

    bool NeedsDepthPyramid(const VolumeStack& stack)
    {
        return stack.IsActive<ScreenSpaceAmbientOcclusion>() || stack.IsActive<ScreenSpaceReflection>();
    }

    DepthPyramid AddDepthPyramidPasses(RenderGraph::RenderGraph& graph, const DepthPyramidResources& resources,
                                       RenderGraph::TextureHandle depth, uint32_t width, uint32_t height)
    {
        DepthPyramid pyramid;
        pyramid.levels[0] = {depth, width, height};
        pyramid.level_count = 1;
        while (pyramid.levels[pyramid.level_count - 1].width > 1 || pyramid.levels[pyramid.level_count - 1].height > 1)
        {
            Check(pyramid.level_count < DepthPyramid::MAX_LEVELS, "深度のピラミッドの段が多すぎる");
            const DepthPyramidLevel source = pyramid.levels[pyramid.level_count - 1];
            DepthPyramidLevel target;
            target.width = std::max(1u, (source.width + 1) / 2);
            target.height = std::max(1u, (source.height + 1) / 2);
            const std::string_view name = LEVEL_NAMES[pyramid.level_count];
            // AddPass は setup を呼んでから execute を受け取るので、setup が作ったハンドルを execute に書き込める。
            DepthPyramidExecute execute{resources, source, target};
            graph.AddPass(
                name,
                [&execute, &target, source, name](RenderGraph::RenderGraphBuilder& builder) {
                    builder.Read(source.texture);
                    target.texture = builder.Create(
                        name, {.width = target.width, .height = target.height, .format = Rhi::Format::R32Float});
                    builder.Write(target.texture);
                    execute.target = target;
                },
                std::move(execute));
            pyramid.levels[pyramid.level_count] = target;
            ++pyramid.level_count;
        }
        return pyramid;
    }
}
