#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Common/Tolerances.h"
#include "Core/ImageCompare.h"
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

    constexpr uint32_t WIDTH = 256;
    constexpr uint32_t HEIGHT = 256;
    constexpr std::array<float, 4> CLEAR_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};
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

    // 作った直後の描画先は、最初の操作がクリアでないと Debug Layer がエラーにする。
    void DrawFullScreen(Rg::RenderGraphContext& context, const Rhi::DescriptorHeap& heap,
                        const Rhi::RootSignature& root, const Rhi::GraphicsPipelineState& pipeline,
                        Rg::TextureHandle source, Rg::TextureHandle target, const std::array<float, 4>& clear_color)
    {
        Rhi::CommandList& commands = context.GetCommandList();
        commands.ClearRenderTarget(context.GetTexture(target), clear_color);
        commands.SetDescriptorHeaps(heap);
        commands.SetPipeline(root, pipeline, context.GetTexture(target));
        std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants = {};
        constants[0] = context.GetSrvIndex(source);
        constants[1] = Rhi::POINT_SAMPLER_INDEX;
        commands.SetRootConstants(std::span<const uint32_t>(constants));
        commands.SetViewportAndScissor(WIDTH, HEIGHT);
        commands.Draw(6);
    }

    // 3 パス（FR-RG-01）と、中間のコピーを足した 4 パスを、渡されたプールで描いて読み戻す。
    class Fixture
    {
      public:
        Fixture()
        {
            auto created_device =
                Rhi::Device::Create({.enable_debug_layer = true, .enable_gpu_based_validation = true});
            REQUIRE(created_device.has_value());
            this->device = std::move(*created_device);
            Rhi::ShaderCompiler compiler;
            const Rhi::ShaderBinary triangle_vertex =
                CompileShader(compiler, "Triangle.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
            const Rhi::ShaderBinary triangle_pixel =
                CompileShader(compiler, "Triangle.hlsl", "PSMain", Rhi::ShaderStage::Pixel);
            const Rhi::ShaderBinary invert_vertex =
                CompileShader(compiler, "Invert.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
            const Rhi::ShaderBinary invert_pixel =
                CompileShader(compiler, "Invert.hlsl", "PSMain", Rhi::ShaderStage::Pixel);
            const Rhi::ShaderBinary quad_vertex =
                CompileShader(compiler, "TexturedQuad.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
            const Rhi::ShaderBinary quad_pixel =
                CompileShader(compiler, "TexturedQuad.hlsl", "PSMain", Rhi::ShaderStage::Pixel);

            auto created_heap = Rhi::DescriptorHeap::Create(*this->device);
            REQUIRE(created_heap.has_value());
            this->heap = std::move(*created_heap);
            Rhi::CreateDefaultSamplers(*this->device, *this->heap);
            auto created_root = Rhi::RootSignature::Create(*this->device);
            REQUIRE(created_root.has_value());
            this->root = std::move(*created_root);
            auto triangle = Rhi::GraphicsPipelineState::Create(*this->device, *this->root, triangle_vertex,
                                                               triangle_pixel, Rhi::Format::Rgba8Unorm);
            auto invert = Rhi::GraphicsPipelineState::Create(*this->device, *this->root, invert_vertex, invert_pixel,
                                                             Rhi::Format::Rgba8Unorm);
            auto quad = Rhi::GraphicsPipelineState::Create(*this->device, *this->root, quad_vertex, quad_pixel,
                                                           Rhi::Format::Rgba8Unorm);
            REQUIRE(triangle.has_value());
            REQUIRE(invert.has_value());
            REQUIRE(quad.has_value());
            this->triangle_pipeline = std::move(*triangle);
            this->invert_pipeline = std::move(*invert);
            this->quad_pipeline = std::move(*quad);
            auto created_commands = Rhi::CommandList::Create(*this->device);
            REQUIRE(created_commands.has_value());
            this->commands = std::move(*created_commands);
            auto created_timer = Rg::GpuTimer::Create(*this->device, 1);
            REQUIRE(created_timer.has_value());
            this->timer = std::move(*created_timer);
        }

        [[nodiscard]] Rhi::Device& GetDevice() const
        {
            return *this->device;
        }

        [[nodiscard]] std::unique_ptr<Rg::TransientResourcePool> CreatePool() const
        {
            auto pool = Rg::TransientResourcePool::Create(*this->device, *this->heap);
            REQUIRE(pool.has_value());
            return std::move(*pool);
        }

        // placements には、A、B、C（3 パスなら A、B）の配置を、描いたあとで入れる。
        std::vector<uint8_t> Render(Rg::TransientResourcePool& pool, bool with_copy_pass,
                                    std::vector<Rg::TransientPlacement>* placements = nullptr)
        {
            auto output =
                Rhi::Texture::CreateRenderTarget(*this->device, WIDTH, HEIGHT, Rhi::Format::Rgba8Unorm, CLEAR_COLOR);
            REQUIRE(output.has_value());
            auto readback = Rhi::ReadbackBuffer::Create(*this->device, **output);
            REQUIRE(readback.has_value());

            const Rhi::DescriptorHeap* heap_pointer = this->heap.get();
            const Rhi::RootSignature* root_pointer = this->root.get();
            const Rhi::GraphicsPipelineState* triangle_pointer = this->triangle_pipeline.get();
            const Rhi::GraphicsPipelineState* invert_pointer = this->invert_pipeline.get();
            const Rhi::GraphicsPipelineState* quad_pointer = this->quad_pipeline.get();

            Rg::RenderGraph graph;
            const Rg::TextureHandle imported_output =
                graph.ImportTexture("Output", {.width = WIDTH,
                                               .height = HEIGHT,
                                               .format = Rhi::Format::Rgba8Unorm,
                                               .initial_state = Rhi::ResourceState::RenderTarget,
                                               .final_state = Rhi::ResourceState::CopySource});
            graph.SetImportedTexture(imported_output, **output);
            Rg::TextureHandle a;
            Rg::TextureHandle b;
            Rg::TextureHandle c;
            const Rg::TextureDesc desc = {.width = WIDTH,
                                          .height = HEIGHT,
                                          .format = Rhi::Format::Rgba8Unorm,
                                          .clear_color = DEFAULT_CLEAR_COLOR};
            graph.AddPass(
                "Draw",
                [&](Rg::RenderGraphBuilder& builder) {
                    a = builder.Create("A", {.width = WIDTH,
                                             .height = HEIGHT,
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
                    list.SetViewportAndScissor(WIDTH, HEIGHT);
                    list.Draw(3);
                });
            // B = 1 - A
            graph.AddPass(
                "Invert",
                [&](Rg::RenderGraphBuilder& builder) {
                    builder.Read(a);
                    b = builder.Create("B", desc);
                    builder.Write(b);
                },
                [heap_pointer, root_pointer, invert_pointer, &a, &b](Rg::RenderGraphContext& context) {
                    DrawFullScreen(context, *heap_pointer, *root_pointer, *invert_pointer, a, b, DEFAULT_CLEAR_COLOR);
                });
            Rg::TextureHandle last = b;
            if (with_copy_pass)
            {
                // A と C の寿命は重ならないので、同じメモリに置かれる。
                graph.AddPass(
                    "CopyB",
                    [&](Rg::RenderGraphBuilder& builder) {
                        builder.Read(b);
                        c = builder.Create("C", desc);
                        builder.Write(c);
                    },
                    [heap_pointer, root_pointer, quad_pointer, &b, &c](Rg::RenderGraphContext& context) {
                        DrawFullScreen(context, *heap_pointer, *root_pointer, *quad_pointer, b, c, DEFAULT_CLEAR_COLOR);
                    });
                last = c;
            }
            graph.AddPass(
                "CopyToOutput",
                [&](Rg::RenderGraphBuilder& builder) {
                    builder.Read(last);
                    builder.Write(imported_output);
                },
                [heap_pointer, root_pointer, quad_pointer, &last, imported_output](Rg::RenderGraphContext& context) {
                    DrawFullScreen(context, *heap_pointer, *root_pointer, *quad_pointer, last, imported_output,
                                   CLEAR_COLOR);
                });

            const Rg::CompiledGraph& compiled = graph.Compile();
            REQUIRE((*this->commands).Begin().has_value());
            REQUIRE(this->timer->BeginFrame(*this->commands).has_value());
            REQUIRE(graph.Execute(pool, *this->commands, this->markers, *this->timer).has_value());
            this->timer->EndFrame(*this->commands);
            this->commands->CopyTextureToReadback(**output, **readback);
            REQUIRE(this->commands->End().has_value());
            REQUIRE(this->device->ExecuteAndWait(*this->commands).has_value());
            pool.Collect(UINT64_MAX);
            this->heap->ReclaimResourceIndices(UINT64_MAX);

            if (placements != nullptr)
            {
                placements->clear();
                for (const Rg::TextureHandle handle : {a, b, c})
                {
                    if (handle.IsValid())
                    {
                        placements->push_back(pool.GetPlacement(compiled.transient_index_of_resource[handle.index]));
                    }
                }
            }
            const auto pixels = (*readback)->Read();
            REQUIRE(pixels.has_value());
            return *pixels;
        }

      private:
        std::unique_ptr<Rhi::Device> device;
        std::unique_ptr<Rhi::DescriptorHeap> heap;
        std::unique_ptr<Rhi::RootSignature> root;
        std::unique_ptr<Rhi::GraphicsPipelineState> triangle_pipeline;
        std::unique_ptr<Rhi::GraphicsPipelineState> invert_pipeline;
        std::unique_ptr<Rhi::GraphicsPipelineState> quad_pipeline;
        std::unique_ptr<Rhi::CommandList> commands;
        Rhi::GpuMarkers markers;
        std::unique_ptr<Rg::GpuTimer> timer;
    };

    void CheckSameImage(const std::vector<uint8_t>& candidate, const std::vector<uint8_t>& reference,
                        std::string_view label)
    {
        REQUIRE(candidate.size() == reference.size());
        const auto result = SDEngine::CompareImages(candidate, reference, WIDTH, HEIGHT);
        // tolerances.json の値は 1/255 を単位にした数（Common/Tolerances.h）なので、誤差を 255 倍して比べる。
        const double mean_tolerance = SDEngine::Tests::GetTolerance("capture_pair.mean_absolute_error");
        const double max_tolerance = SDEngine::Tests::GetTolerance("capture_pair.max_error");
        MESSAGE(label << " max error: " << result.max_error * 255.0 << "/255");
        CHECK(result.mean_absolute_error * 255.0 <= mean_tolerance);
        CHECK(result.max_error * 255.0 <= max_tolerance);
    }
}

TEST_CASE("aliasing on and off produce the same image")
{
    Fixture fixture;
    const auto pool_on = fixture.CreatePool();
    const auto pool_off = fixture.CreatePool();
    pool_off->SetAliasingEnabled(false);
    const auto pool_three = fixture.CreatePool();

    std::vector<Rg::TransientPlacement> on_placements;
    std::vector<Rg::TransientPlacement> off_placements;
    const std::vector<uint8_t> with_aliasing = fixture.Render(*pool_on, true, &on_placements);
    const std::vector<uint8_t> without_aliasing = fixture.Render(*pool_off, true, &off_placements);
    const std::vector<uint8_t> three_pass = fixture.Render(*pool_three, false);

    // A と C は同じメモリを使い、B は別の範囲にいる。エイリアスなしは、すべて別の範囲にいる。
    REQUIRE(on_placements.size() == 3);
    REQUIRE(off_placements.size() == 3);
    CHECK(on_placements[0].heap == on_placements[2].heap);
    CHECK(on_placements[0].offset == on_placements[2].offset);
    CHECK(on_placements[1].offset != on_placements[0].offset);
    CHECK(off_placements[0].offset != off_placements[2].offset);
    CHECK(pool_on->GetAliasingSavingsBytes() == on_placements[2].size);
    CHECK(pool_off->GetAliasingSavingsBytes() == 0);

    CheckSameImage(with_aliasing, without_aliasing, "aliasing on/off");
    // 4 パスの最後の画像は、3 パスと同じ（中間の写しを足しただけ）。
    CheckSameImage(with_aliasing, three_pass, "4 passes vs 3 passes");

    // 2 フレーム目は作り直さず、前のフレームの最後のリソースから切り替える。
    const std::vector<uint8_t> second_frame = fixture.Render(*pool_on, true);
    CheckSameImage(second_frame, without_aliasing, "aliasing second frame");
    CHECK(pool_on->GetRebuildCount() == 1);
    CHECK(fixture.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("switching aliasing on a pool rebuilds the resources and keeps the image")
{
    Fixture fixture;
    const auto pool = fixture.CreatePool();
    const std::vector<uint8_t> first = fixture.Render(*pool, true);
    pool->SetAliasingEnabled(false);
    std::vector<Rg::TransientPlacement> placements;
    const std::vector<uint8_t> second = fixture.Render(*pool, true, &placements);
    CHECK(pool->GetRebuildCount() == 2);
    CHECK(placements[0].offset != placements[2].offset);
    CheckSameImage(second, first, "aliasing switched");
    CHECK(fixture.GetDevice().GetDebugMessageCount() == 0);
}
