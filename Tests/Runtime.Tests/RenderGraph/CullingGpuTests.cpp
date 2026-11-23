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
    constexpr std::array<float, 24> VERTICES = {-0.75f, 0.75f, 0, 1, 1, 0,      0, 1, 0.75f, 0.5f, 0, 1,
                                                0,      1,     0, 1, 0, -0.75f, 0, 1, 0,     0,    1, 1};

    Rhi::ShaderBinary CompileShader(Rhi::ShaderCompiler& compiler, std::string_view file, std::string_view entry,
                                    Rhi::ShaderStage stage)
    {
        const auto directory = Rhi::GetShaderDirectory();
        REQUIRE(directory.has_value());
        auto binary = compiler.Compile(*directory / file, entry, stage);
        REQUIRE(binary.has_value());
        return std::move(*binary);
    }
}

// FR-RG-01 の 3 パスに、出力を使わないダミーパスを足し、ダミーの execute が呼ばれないことを実際の実行で確かめる。
TEST_CASE("the execute callback of a culled pass is never called")
{
    const auto device = Rhi::Device::Create({.enable_debug_layer = true, .enable_gpu_based_validation = true});
    REQUIRE(device.has_value());
    Rhi::ShaderCompiler compiler;
    const Rhi::ShaderBinary triangle_vertex =
        CompileShader(compiler, "Triangle.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
    const Rhi::ShaderBinary triangle_pixel =
        CompileShader(compiler, "Triangle.hlsl", "PSMain", Rhi::ShaderStage::Pixel);
    const auto heap = Rhi::DescriptorHeap::Create(**device);
    REQUIRE(heap.has_value());
    Rhi::CreateDefaultSamplers(**device, **heap);
    const auto root = Rhi::RootSignature::Create(**device);
    REQUIRE(root.has_value());
    const auto triangle_pipeline =
        Rhi::GraphicsPipelineState::Create(**device, **root, triangle_vertex, triangle_pixel, Rhi::Format::Rgba8Unorm);
    REQUIRE(triangle_pipeline.has_value());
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
    const Rhi::GraphicsPipelineState* triangle_pointer = triangle_pipeline->get();

    uint32_t dummy_calls = 0;
    uint32_t draw_calls = 0;
    Rg::RenderGraph graph;
    for (uint32_t frame = 0; frame < 3; ++frame)
    {
        graph.Reset();
        const Rg::TextureHandle imported_output = graph.ImportTexture(
            "Output", {.width = IMAGE_SIZE,
                       .height = IMAGE_SIZE,
                       .format = Rhi::Format::Rgba8Unorm,
                       .initial_state = frame == 0 ? Rhi::ResourceState::RenderTarget : Rhi::ResourceState::CopySource,
                       .final_state = Rhi::ResourceState::CopySource});
        graph.SetImportedTexture(imported_output, **output);
        Rg::TextureHandle a;
        Rg::TextureHandle dummy_target;
        graph.AddPass(
            "Dummy",
            [&](Rg::RenderGraphBuilder& builder) {
                dummy_target = builder.Create("Unused", {.width = IMAGE_SIZE,
                                                         .height = IMAGE_SIZE,
                                                         .format = Rhi::Format::Rgba8Unorm,
                                                         .clear_color = CLEAR_COLOR});
                builder.Write(dummy_target);
            },
            [&dummy_calls](Rg::RenderGraphContext&) { ++dummy_calls; });
        graph.AddPass(
            "Draw",
            [&](Rg::RenderGraphBuilder& builder) {
                a = builder.Create("A", {.width = IMAGE_SIZE,
                                         .height = IMAGE_SIZE,
                                         .format = Rhi::Format::Rgba8Unorm,
                                         .clear_color = CLEAR_COLOR});
                builder.Write(a);
            },
            [heap_pointer, root_pointer, triangle_pointer, &a, &draw_calls](Rg::RenderGraphContext& context) {
                ++draw_calls;
                Rhi::CommandList& list = context.GetCommandList();
                Rhi::Texture& target = context.GetTexture(a);
                list.ClearRenderTarget(target, CLEAR_COLOR);
                list.SetDescriptorHeaps(*heap_pointer);
                list.SetPipeline(*root_pointer, *triangle_pointer, target);
                list.SetRootConstants(VERTICES);
                list.SetViewportAndScissor(IMAGE_SIZE, IMAGE_SIZE);
                list.Draw(3);
            });
        graph.AddPass(
            "CopyToOutput",
            [&](Rg::RenderGraphBuilder& builder) {
                builder.Read(a);
                builder.Write(imported_output);
            },
            [imported_output](Rg::RenderGraphContext& context) {
                // 画像の中身は FR-RG-01 の画像テストで確かめる。ここは、取り込んだ出力へのクリアだけを行う。
                context.GetCommandList().ClearRenderTarget(context.GetTexture(imported_output), CLEAR_COLOR);
            });

        const Rg::CompiledGraph& compiled = graph.Compile();
        REQUIRE(compiled.IsCulled(0));
        REQUIRE(compiled.GetExecutionList().size() == 2);
        REQUIRE((*commands)->Begin().has_value());
        REQUIRE((*timer)->BeginFrame(**commands).has_value());
        REQUIRE(graph.Execute(**pool, **commands, markers, **timer).has_value());
        (*timer)->EndFrame(**commands);
        REQUIRE((*commands)->End().has_value());
        REQUIRE((*device)->ExecuteAndWait(**commands).has_value());
        (*pool)->Collect(UINT64_MAX);
        (*heap)->ReclaimResourceIndices(UINT64_MAX);
    }
    CHECK(dummy_calls == 0);
    CHECK(draw_calls == 3);
    // ダミーのリソースは作られない（A だけ）。
    CHECK((*pool)->GetLiveCount() == 1);
    CHECK((*device)->GetDebugMessageCount() == 0);
}

TEST_CASE("Execute does nothing and raises no debug message when every pass is culled")
{
    const auto device = Rhi::Device::Create({.enable_debug_layer = true, .enable_gpu_based_validation = true});
    REQUIRE(device.has_value());
    const auto heap = Rhi::DescriptorHeap::Create(**device);
    REQUIRE(heap.has_value());
    const auto commands = Rhi::CommandList::Create(**device);
    REQUIRE(commands.has_value());
    const auto pool = Rg::TransientResourcePool::Create(**device, **heap);
    REQUIRE(pool.has_value());
    Rhi::GpuMarkers markers;
    const auto timer = Rg::GpuTimer::Create(**device, 1);
    REQUIRE(timer.has_value());

    uint32_t calls = 0;
    Rg::RenderGraph graph;
    graph.AddPass(
        "Dummy",
        [](Rg::RenderGraphBuilder& builder) {
            builder.Write(builder.Create("Unused", {.width = IMAGE_SIZE,
                                                    .height = IMAGE_SIZE,
                                                    .format = Rhi::Format::Rgba8Unorm,
                                                    .clear_color = CLEAR_COLOR}));
        },
        [&calls](Rg::RenderGraphContext&) { ++calls; });
    graph.Compile();
    REQUIRE((*commands)->Begin().has_value());
    REQUIRE((*timer)->BeginFrame(**commands).has_value());
    REQUIRE(graph.Execute(**pool, **commands, markers, **timer).has_value());
    (*timer)->EndFrame(**commands);
    REQUIRE((*commands)->End().has_value());
    REQUIRE((*device)->ExecuteAndWait(**commands).has_value());
    CHECK(calls == 0);
    CHECK((*pool)->GetLiveCount() == 0);
    CHECK((*device)->GetDebugMessageCount() == 0);
}
