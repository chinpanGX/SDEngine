#include "pch.h"
#include "RenderPipeline/ScreenSpace/ContactShadowsPass.h"

#include <array>
#include <bit>
#include <span>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/ScreenSpace/ContactShadows.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        // output のハンドルは setup で決まる。
        struct ContactShadowsExecute
        {
            const ContactShadowsResources* resources =
                nullptr; // execute のキャプチャを上限に収めるため、ポインタで持つ
            ContactShadowsInputs inputs;
            float length = 0.0f;
            RenderGraph::TextureHandle output;

            void operator()(RenderGraph::RenderGraphContext& context) const
            {
                auto& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*this->resources->heap);
                commands.SetPipeline(*this->resources->root, *this->resources->pipeline,
                                     context.GetTexture(this->output));
                commands.SetViewportAndScissor(this->inputs.width, this->inputs.height);
                // ContactShadows.hlsl の冒頭の並び。
                const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants = {
                    this->inputs.ring_index,
                    this->inputs.frame_offset,
                    context.GetTexture(this->inputs.depth).GetSrvIndex(),
                    std::bit_cast<uint32_t>(this->length),
                    this->inputs.width,
                    this->inputs.height};
                commands.SetRootConstants(std::span<const uint32_t>(constants));
                commands.Draw(3);
            }
        };
    }

    Result<std::unique_ptr<Rhi::GraphicsPipelineState>> CreateContactShadowsPipeline(
        Rhi::Device& device, const Rhi::RootSignature& root, Rhi::ShaderCompiler& compiler,
        const std::filesystem::path& shader_directory)
    {
        const std::filesystem::path path = shader_directory / "ScreenSpace" / "ContactShadows.hlsl";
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

    RenderGraph::TextureHandle AddContactShadowsPass(RenderGraph::RenderGraph& graph,
                                                     const ContactShadowsResources& resources,
                                                     const ContactShadowsInputs& inputs, const ContactShadows& settings)
    {
        // AddPass は setup を呼んでから execute を受け取るので、setup が作ったハンドルを execute に書き込める。
        ContactShadowsExecute execute{&resources, inputs, settings.length.value, {}};
        RenderGraph::TextureHandle output;
        graph.AddPass(
            "Contact Shadows",
            [&execute, &output, &inputs](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(inputs.depth);
                output =
                    builder.Create("Contact Shadows Mask",
                                   {.width = inputs.width, .height = inputs.height, .format = Rhi::Format::R32Float});
                builder.Write(output);
                execute.output = output;
            },
            std::move(execute));
        return output;
    }
}
