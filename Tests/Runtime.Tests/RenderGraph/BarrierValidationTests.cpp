#include <array>
#include <cstdint>
#include <span>
#include <string_view>

#include <doctest/doctest.h>

#include "RenderGraph/GpuTimer.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/GpuMarkers.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"

namespace
{
    namespace Rhi = SDEngine::RenderHardwareInterface;
    namespace Rg = SDEngine::RenderGraph;

    constexpr uint32_t IMAGE_SIZE = 64;
    constexpr std::array<float, 4> CLEAR_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};
}

// 受け入れ条件 1（Debug Layer のバリアの警告が 0）。GPU-Based Validation も有効にして、Debug Layer のエラーと警告の
// すべてを数える。グラフの中のコマンドは、バリアを RenderGraph の計画だけで出す（パスの execute は状態を遷移させない
// コマンドだけを使う）。
TEST_CASE("a graph with a render target, a shader read and an imported output runs with no barrier warnings")
{
    auto device = Rhi::Device::Create({.enable_debug_layer = true, .enable_gpu_based_validation = true});
    REQUIRE(device.has_value());
    Rhi::ShaderCompiler compiler;
    const auto directory = Rhi::GetShaderDirectory();
    REQUIRE(directory.has_value());
    const auto vertex = compiler.Compile(*directory / "TexturedQuad.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
    const auto pixel = compiler.Compile(*directory / "TexturedQuad.hlsl", "PSMain", Rhi::ShaderStage::Pixel);
    REQUIRE(vertex.has_value());
    REQUIRE(pixel.has_value());

    const auto heap = Rhi::DescriptorHeap::Create(**device);
    REQUIRE(heap.has_value());
    Rhi::CreateDefaultSamplers(**device, **heap);
    const auto root = Rhi::RootSignature::Create(**device);
    REQUIRE(root.has_value());
    const auto pipeline =
        Rhi::GraphicsPipelineState::Create(**device, **root, *vertex, *pixel, Rhi::Format::Rgba8Unorm);
    REQUIRE(pipeline.has_value());
    const auto output =
        Rhi::Texture::CreateRenderTarget(**device, IMAGE_SIZE, IMAGE_SIZE, Rhi::Format::Rgba8Unorm, CLEAR_COLOR);
    REQUIRE(output.has_value());
    const auto commands = Rhi::CommandList::Create(**device);
    REQUIRE(commands.has_value());
    const auto pool = Rg::TransientResourcePool::Create(**device, **heap);
    REQUIRE(pool.has_value());
    Rhi::GpuMarkers markers;
    const auto timer = Rg::GpuTimer::Create(**device, 1);
    REQUIRE(timer.has_value());

    const Rhi::DescriptorHeap* heap_pointer = heap->get();
    const Rhi::RootSignature* root_pointer = root->get();
    const Rhi::GraphicsPipelineState* pipeline_pointer = pipeline->get();
    Rg::RenderGraph graph;

    // 出力は Present で受け渡す（毎フレーム Present -> RenderTarget -> Present）。
    Rhi::CommandList& list = **commands;
    {
        REQUIRE(list.Begin().has_value());
        list.Transition(**output, Rhi::ToD3D12State(Rhi::ResourceState::Present));
        REQUIRE(list.End().has_value());
        REQUIRE((*device)->ExecuteAndWait(list).has_value());
    }

    for (uint32_t frame = 0; frame < 3; ++frame)
    {
        graph.Reset();
        const Rg::TextureHandle imported = graph.ImportTexture("Output", {.width = IMAGE_SIZE,
                                                                          .height = IMAGE_SIZE,
                                                                          .format = Rhi::Format::Rgba8Unorm,
                                                                          .initial_state = Rhi::ResourceState::Present,
                                                                          .final_state = Rhi::ResourceState::Present});
        graph.SetImportedTexture(imported, **output);
        Rg::TextureHandle a;
        graph.AddPass(
            "Clear",
            [&](Rg::RenderGraphBuilder& builder) {
                a = builder.Create("A", {.width = IMAGE_SIZE,
                                         .height = IMAGE_SIZE,
                                         .format = Rhi::Format::Rgba8Unorm,
                                         .clear_color = CLEAR_COLOR});
                builder.Write(a);
            },
            [&a](Rg::RenderGraphContext& context) {
                // 計画の遷移だけで状態が合う: 前のフレームのあとも、パスの始まりで RenderTarget のまま。
                CHECK(context.GetTexture(a).GetState() == Rhi::ToD3D12State(Rhi::ResourceState::RenderTarget));
                context.GetCommandList().ClearRenderTarget(context.GetTexture(a), CLEAR_COLOR);
            });
        graph.AddPass(
            "CopyToOutput",
            [&](Rg::RenderGraphBuilder& builder) {
                builder.Read(a);
                builder.Write(imported);
            },
            [heap_pointer, root_pointer, pipeline_pointer, &a, imported](Rg::RenderGraphContext& context) {
                Rhi::CommandList& commands_in_pass = context.GetCommandList();
                commands_in_pass.ClearRenderTarget(context.GetTexture(imported), CLEAR_COLOR);
                commands_in_pass.SetDescriptorHeaps(*heap_pointer);
                commands_in_pass.SetPipeline(*root_pointer, *pipeline_pointer, context.GetTexture(imported));
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants = {};
                constants[0] = context.GetSrvIndex(a);
                constants[1] = Rhi::POINT_SAMPLER_INDEX;
                commands_in_pass.SetRootConstants(std::span<const uint32_t>(constants));
                commands_in_pass.SetViewportAndScissor(IMAGE_SIZE, IMAGE_SIZE);
                commands_in_pass.Draw(6);
            });

        graph.Compile();
        REQUIRE(list.Begin().has_value());
        REQUIRE((*timer)->BeginFrame(list).has_value());
        REQUIRE(graph.Execute(**pool, list, markers, **timer).has_value());
        (*timer)->EndFrame(list);
        REQUIRE(list.End().has_value());
        REQUIRE((*device)->ExecuteAndWait(list).has_value());
        (*pool)->Collect(UINT64_MAX);
        (*heap)->ReclaimResourceIndices(UINT64_MAX);
        CHECK((*output)->GetState() == Rhi::ToD3D12State(Rhi::ResourceState::Present));
    }
    CHECK((*device)->GetDebugMessageCount() == 0);
}
