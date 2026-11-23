#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "RenderGraph/GpuTimer.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/GpuMarkers.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"

namespace
{
    namespace Rhi = SDEngine::RenderHardwareInterface;
    namespace Rg = SDEngine::RenderGraph;

    constexpr uint32_t IMAGE_SIZE = 256;
    constexpr std::array<float, 4> CLEAR_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};
    // TextureDesc の既定のクリア色。
    constexpr std::array<float, 4> DEFAULT_CLEAR_COLOR = {0.0f, 0.0f, 0.0f, 1.0f};
    // FR-RHI-02 の三角形（TriangleTests と同じ頂点）。各頂点は位置と RGBA の順。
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

    // 画面いっぱいの四角形で、source を読んで target に描く（Invert.hlsl と TexturedQuad.hlsl）。
    void DrawFullScreen(Rg::RenderGraphContext& context, const Rhi::DescriptorHeap& heap,
                        const Rhi::RootSignature& root, const Rhi::GraphicsPipelineState& pipeline,
                        Rg::TextureHandle source, Rg::TextureHandle target, const std::array<float, 4>& clear_color)
    {
        Rhi::CommandList& commands = context.GetCommandList();
        // 作った直後のレンダーターゲットは、最初の操作がクリアでないと Debug Layer がエラーにする。
        commands.ClearRenderTarget(context.GetTexture(target), clear_color);
        commands.SetDescriptorHeaps(heap);
        commands.SetPipeline(root, pipeline, context.GetTexture(target));
        std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants = {};
        constants[0] = context.GetSrvIndex(source);
        constants[1] = Rhi::POINT_SAMPLER_INDEX;
        commands.SetRootConstants(std::span<const uint32_t>(constants));
        commands.SetViewportAndScissor(IMAGE_SIZE, IMAGE_SIZE);
        commands.Draw(6);
    }
}

// 受け入れ条件 1 の構成（FR-RG-01）を、読み戻した値でも確かめる。
TEST_CASE("three passes: draw, invert, copy to output")
{
    const auto device = Rhi::Device::Create({.enable_debug_layer = true, .enable_gpu_based_validation = true});
    REQUIRE(device.has_value());
    Rhi::ShaderCompiler compiler;
    const Rhi::ShaderBinary triangle_vertex =
        CompileShader(compiler, "Triangle.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
    const Rhi::ShaderBinary triangle_pixel =
        CompileShader(compiler, "Triangle.hlsl", "PSMain", Rhi::ShaderStage::Pixel);
    const Rhi::ShaderBinary invert_vertex = CompileShader(compiler, "Invert.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
    const Rhi::ShaderBinary invert_pixel = CompileShader(compiler, "Invert.hlsl", "PSMain", Rhi::ShaderStage::Pixel);
    const Rhi::ShaderBinary quad_vertex =
        CompileShader(compiler, "TexturedQuad.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
    const Rhi::ShaderBinary quad_pixel =
        CompileShader(compiler, "TexturedQuad.hlsl", "PSMain", Rhi::ShaderStage::Pixel);

    const auto heap = Rhi::DescriptorHeap::Create(**device);
    REQUIRE(heap.has_value());
    Rhi::CreateDefaultSamplers(**device, **heap);
    const auto root = Rhi::RootSignature::Create(**device);
    REQUIRE(root.has_value());
    const auto triangle_pipeline =
        Rhi::GraphicsPipelineState::Create(**device, **root, triangle_vertex, triangle_pixel, Rhi::Format::Rgba8Unorm);
    const auto invert_pipeline =
        Rhi::GraphicsPipelineState::Create(**device, **root, invert_vertex, invert_pixel, Rhi::Format::Rgba8Unorm);
    const auto quad_pipeline =
        Rhi::GraphicsPipelineState::Create(**device, **root, quad_vertex, quad_pixel, Rhi::Format::Rgba8Unorm);
    REQUIRE(triangle_pipeline.has_value());
    REQUIRE(invert_pipeline.has_value());
    REQUIRE(quad_pipeline.has_value());
    const auto output =
        Rhi::Texture::CreateRenderTarget(**device, IMAGE_SIZE, IMAGE_SIZE, Rhi::Format::Rgba8Unorm, CLEAR_COLOR);
    REQUIRE(output.has_value());
    const auto readback = Rhi::ReadbackBuffer::Create(**device, **output);
    REQUIRE(readback.has_value());
    const auto commands = Rhi::CommandList::Create(**device);
    REQUIRE(commands.has_value());

    // 期待値: 三角形だけを描いた画像（グラフを使わない）。
    const auto reference_target =
        Rhi::Texture::CreateRenderTarget(**device, IMAGE_SIZE, IMAGE_SIZE, Rhi::Format::Rgba8Unorm, CLEAR_COLOR);
    REQUIRE(reference_target.has_value());
    const auto reference_readback = Rhi::ReadbackBuffer::Create(**device, **reference_target);
    REQUIRE(reference_readback.has_value());
    REQUIRE((*commands)->Begin().has_value());
    (*commands)->ClearRenderTarget(**reference_target, CLEAR_COLOR);
    (*commands)->SetDescriptorHeaps(**heap);
    (*commands)->SetPipeline(**root, **triangle_pipeline, **reference_target);
    (*commands)->SetRootConstants(VERTICES);
    (*commands)->SetViewportAndScissor(IMAGE_SIZE, IMAGE_SIZE);
    (*commands)->Draw(3);
    (*commands)->CopyTextureToReadback(**reference_target, **reference_readback);
    REQUIRE((*commands)->End().has_value());
    REQUIRE((*device)->ExecuteAndWait(**commands).has_value());
    const auto triangle_pixels = (*reference_readback)->Read();
    REQUIRE(triangle_pixels.has_value());
    std::vector<uint8_t> expected = *triangle_pixels;
    for (uint32_t pixel = 0; pixel < IMAGE_SIZE * IMAGE_SIZE; ++pixel)
    {
        for (uint32_t channel = 0; channel < 3; ++channel)
        {
            expected[4 * pixel + channel] = static_cast<uint8_t>(255 - expected[4 * pixel + channel]);
        }
    }
    // 三角形の中と外で値が違う（全面が同じ値の画像では、パスのつながりを確かめられない）。
    REQUIRE(expected[0] != expected[4 * (106 * IMAGE_SIZE + 128)]);

    const Rhi::DescriptorHeap* heap_pointer = heap->get();
    const Rhi::RootSignature* root_pointer = root->get();
    const Rhi::GraphicsPipelineState* triangle_pointer = triangle_pipeline->get();
    const Rhi::GraphicsPipelineState* invert_pointer = invert_pipeline->get();
    const Rhi::GraphicsPipelineState* quad_pointer = quad_pipeline->get();

    const auto pool = Rg::TransientResourcePool::Create(**device, **heap);
    REQUIRE(pool.has_value());
    Rhi::GpuMarkers markers;
    const auto timer = Rg::GpuTimer::Create(**device, 1);
    REQUIRE(timer.has_value());
    Rg::RenderGraph graph;

    // 2 フレーム続けて同じ形で組み、2 フレーム目はトランジェントを作り直さないことも確かめる。
    for (uint32_t frame = 0; frame < 2; ++frame)
    {
        graph.Reset();
        // setup が作るハンドルは、execute より後に決まる。execute は、Execute が終わるまで生きるローカルを
        // 参照でキャプチャして読む（登録の時点の値のコピーは、まだ無効なハンドル）。
        const Rg::TextureHandle imported_output = graph.ImportTexture(
            "Output", {.width = IMAGE_SIZE,
                       .height = IMAGE_SIZE,
                       .format = Rhi::Format::Rgba8Unorm,
                       .initial_state = frame == 0 ? Rhi::ResourceState::RenderTarget : Rhi::ResourceState::CopySource,
                       .final_state = Rhi::ResourceState::CopySource});
        graph.SetImportedTexture(imported_output, **output);
        Rg::TextureHandle a;
        Rg::TextureHandle b;
        graph.AddPass(
            "Draw",
            [&](Rg::RenderGraphBuilder& builder) {
                a = builder.Create("A", {.width = IMAGE_SIZE,
                                         .height = IMAGE_SIZE,
                                         .format = Rhi::Format::Rgba8Unorm,
                                         .clear_color = CLEAR_COLOR});
                builder.Write(a);
            },
            [heap_pointer, root_pointer, triangle_pointer, &a](Rg::RenderGraphContext& context) {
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
            "Invert",
            [&](Rg::RenderGraphBuilder& builder) {
                builder.Read(a);
                b = builder.Create("B", {.width = IMAGE_SIZE, .height = IMAGE_SIZE, .format = Rhi::Format::Rgba8Unorm});
                builder.Write(b);
            },
            [heap_pointer, root_pointer, invert_pointer, &a, &b](Rg::RenderGraphContext& context) {
                DrawFullScreen(context, *heap_pointer, *root_pointer, *invert_pointer, a, b, DEFAULT_CLEAR_COLOR);
            });
        graph.AddPass(
            "CopyToOutput",
            [&](Rg::RenderGraphBuilder& builder) {
                builder.Read(b);
                builder.Write(imported_output);
            },
            [heap_pointer, root_pointer, quad_pointer, &b, imported_output](Rg::RenderGraphContext& context) {
                DrawFullScreen(context, *heap_pointer, *root_pointer, *quad_pointer, b, imported_output, CLEAR_COLOR);
            });

        graph.Compile();
        REQUIRE((*commands)->Begin().has_value());
        REQUIRE((*timer)->BeginFrame(**commands).has_value());
        REQUIRE(graph.Execute(**pool, **commands, markers, **timer).has_value());
        (*timer)->EndFrame(**commands);
        (*commands)->CopyTextureToReadback(**output, **readback);
        REQUIRE((*commands)->End().has_value());
        REQUIRE((*device)->ExecuteAndWait(**commands).has_value());
        (*pool)->Collect(UINT64_MAX);
        (*heap)->ReclaimResourceIndices(UINT64_MAX);

        const auto pixels = (*readback)->Read();
        REQUIRE(pixels.has_value());
        REQUIRE(pixels->size() == expected.size());
        CHECK(*pixels == expected);
    }
    CHECK((*pool)->GetRebuildCount() == 1);
    CHECK((*pool)->GetLiveCount() == 2);
    CHECK((*device)->GetDebugMessageCount() == 0);
}
