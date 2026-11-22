#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <set>
#include <span>
#include <string>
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

    // パスの時間が 0 tick にならないよう、ある程度大きな描画先にする。
    constexpr uint32_t IMAGE_SIZE = 1024;
    constexpr std::array<float, 4> CLEAR_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};
    constexpr std::array<float, 4> DEFAULT_CLEAR_COLOR = {0.0f, 0.0f, 0.0f, 1.0f};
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
        commands.SetViewportAndScissor(IMAGE_SIZE, IMAGE_SIZE);
        commands.Draw(6);
    }

    std::set<std::string> NamesOfPassesNotCulled(const Rg::RenderGraph& graph)
    {
        std::set<std::string> names;
        for (const uint32_t pass : graph.GetCompiledGraph().GetExecutionList())
        {
            names.insert(graph.GetPass(pass).name);
        }
        return names;
    }

    // FR-RG-03 のダミーパス（カリングされる）を含む 4 パスのグラフを 1 フレーム描く。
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
            auto created_output = Rhi::Texture::CreateRenderTarget(*this->device, IMAGE_SIZE, IMAGE_SIZE,
                                                                   Rhi::Format::Rgba8Unorm, CLEAR_COLOR);
            REQUIRE(created_output.has_value());
            this->output = std::move(*created_output);
            auto created_commands = Rhi::CommandList::Create(*this->device);
            REQUIRE(created_commands.has_value());
            this->commands = std::move(*created_commands);
            auto created_pool = Rg::TransientResourcePool::Create(*this->device, *this->heap);
            REQUIRE(created_pool.has_value());
            this->pool = std::move(*created_pool);
            auto created_timer = Rg::GpuTimer::Create(*this->device, 2);
            REQUIRE(created_timer.has_value());
            this->timer = std::move(*created_timer);
        }

        // 1 フレーム描いて、GPU の完了を待ち、読める値を取り込む。
        void RenderFrame()
        {
            const Rhi::DescriptorHeap* heap_pointer = this->heap.get();
            const Rhi::RootSignature* root_pointer = this->root.get();
            const Rhi::GraphicsPipelineState* triangle_pointer = this->triangle_pipeline.get();
            const Rhi::GraphicsPipelineState* invert_pointer = this->invert_pipeline.get();
            const Rhi::GraphicsPipelineState* quad_pointer = this->quad_pipeline.get();

            this->graph.Reset();
            const Rg::TextureHandle imported_output = this->graph.ImportTexture(
                "Output", {.width = IMAGE_SIZE,
                           .height = IMAGE_SIZE,
                           .format = Rhi::Format::Rgba8Unorm,
                           .initial_state = this->frame_index == 0 ? Rhi::ResourceState::RenderTarget
                                                                   : Rhi::ResourceState::CopySource,
                           .final_state = Rhi::ResourceState::CopySource});
            this->graph.SetImportedTexture(imported_output, *this->output);
            Rg::TextureHandle a;
            Rg::TextureHandle b;
            Rg::TextureHandle dummy_target;
            this->graph.AddPass(
                "Dummy",
                [&](Rg::RenderGraphBuilder& builder) {
                    dummy_target = builder.Create("Unused", {.width = IMAGE_SIZE,
                                                             .height = IMAGE_SIZE,
                                                             .format = Rhi::Format::Rgba8Unorm,
                                                             .clear_color = CLEAR_COLOR});
                    builder.Write(dummy_target);
                },
                [](Rg::RenderGraphContext&) {});
            this->graph.AddPass(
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
            this->graph.AddPass(
                "Invert",
                [&](Rg::RenderGraphBuilder& builder) {
                    builder.Read(a);
                    b = builder.Create("B",
                                       {.width = IMAGE_SIZE, .height = IMAGE_SIZE, .format = Rhi::Format::Rgba8Unorm});
                    builder.Write(b);
                },
                [heap_pointer, root_pointer, invert_pointer, &a, &b](Rg::RenderGraphContext& context) {
                    DrawFullScreen(context, *heap_pointer, *root_pointer, *invert_pointer, a, b, DEFAULT_CLEAR_COLOR);
                });
            this->graph.AddPass(
                "CopyToOutput",
                [&](Rg::RenderGraphBuilder& builder) {
                    builder.Read(b);
                    builder.Write(imported_output);
                },
                [heap_pointer, root_pointer, quad_pointer, &b, imported_output](Rg::RenderGraphContext& context) {
                    DrawFullScreen(context, *heap_pointer, *root_pointer, *quad_pointer, b, imported_output,
                                   CLEAR_COLOR);
                });

            this->graph.Compile();
            REQUIRE(this->commands->Begin().has_value());
            this->markers.ClearRecords();
            REQUIRE(this->timer->BeginFrame(*this->commands).has_value());
            REQUIRE(this->graph.Execute(*this->pool, *this->commands, this->markers, *this->timer).has_value());
            this->timer->EndFrame(*this->commands);
            REQUIRE(this->commands->End().has_value());
            REQUIRE(this->device->ExecuteAndWait(*this->commands).has_value());
            this->pool->Collect(UINT64_MAX);
            this->heap->ReclaimResourceIndices(UINT64_MAX);
            REQUIRE(this->timer->CollectLatest().has_value());
            ++this->frame_index;
        }

        Rhi::Device& GetDevice() const
        {
            return *this->device;
        }

        Rg::RenderGraph& GetGraph()
        {
            return this->graph;
        }

        Rhi::GpuMarkers& GetMarkers()
        {
            return this->markers;
        }

        Rg::GpuTimer& GetTimer()
        {
            return *this->timer;
        }

      private:
        std::unique_ptr<Rhi::Device> device;
        std::unique_ptr<Rhi::DescriptorHeap> heap;
        std::unique_ptr<Rhi::RootSignature> root;
        std::unique_ptr<Rhi::GraphicsPipelineState> triangle_pipeline;
        std::unique_ptr<Rhi::GraphicsPipelineState> invert_pipeline;
        std::unique_ptr<Rhi::GraphicsPipelineState> quad_pipeline;
        std::unique_ptr<Rhi::Texture> output;
        std::unique_ptr<Rhi::CommandList> commands;
        std::unique_ptr<Rg::TransientResourcePool> pool;
        std::unique_ptr<Rg::GpuTimer> timer;
        Rhi::GpuMarkers markers;
        Rg::RenderGraph graph;
        uint32_t frame_index = 0;
    };
}

TEST_CASE("markers and timestamps cover exactly the passes that are not culled")
{
    Fixture fixture;
    fixture.RenderFrame();
    // 読めた値が、描いたフレームのものであること。
    REQUIRE(fixture.GetTimer().GetTimingsFrame() == fixture.GetTimer().GetRecordedFrame());

    const auto records = fixture.GetMarkers().GetRecords();
    const auto begin_count = std::ranges::count(records, Rhi::GpuMarkerKind::Begin, &Rhi::GpuMarkerRecord::kind);
    const auto end_count = std::ranges::count(records, Rhi::GpuMarkerKind::End, &Rhi::GpuMarkerRecord::kind);
    CHECK(begin_count == end_count);

    std::set<std::string> marker_names;
    for (const auto& record : records)
    {
        if (record.kind == Rhi::GpuMarkerKind::Begin)
        {
            marker_names.insert(record.name);
        }
    }
    const std::set<std::string> expected = NamesOfPassesNotCulled(fixture.GetGraph());
    CHECK(expected.size() == 3);
    CHECK(marker_names == expected);

    const auto timings = fixture.GetTimer().GetPassTimings();
    CHECK(static_cast<int64_t>(timings.size()) == begin_count);
    std::set<std::string> timing_names;
    for (const auto& timing : timings)
    {
        timing_names.insert(timing.name);
        CHECK_MESSAGE(timing.milliseconds > 0.0, timing.name << " の時間: " << timing.milliseconds << " ms");
        CHECK(std::isfinite(timing.milliseconds));
    }
    CHECK(timing_names == expected);
    CHECK(fixture.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("the frame time spans from the first to the last timestamp of the frame")
{
    Fixture fixture;
    fixture.RenderFrame();
    const double frame_milliseconds = fixture.GetTimer().GetFrameMilliseconds();
    CHECK(frame_milliseconds > 0.0);
    CHECK(std::isfinite(frame_milliseconds));
    for (const auto& timing : fixture.GetTimer().GetPassTimings())
    {
        CHECK(frame_milliseconds >= timing.milliseconds);
    }
    CHECK(fixture.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("the timings of a later frame are read at BeginFrame of the frame that reuses the slot")
{
    Fixture fixture;
    fixture.RenderFrame();
    fixture.RenderFrame();
    fixture.RenderFrame();
    // 区画は 2 つなので、3 フレーム目の BeginFrame が 1 フレーム目の結果を読み、そのあと CollectLatest が 3
    // フレーム目を読む。
    CHECK(fixture.GetTimer().GetTimingsFrame() == 3);
    CHECK(fixture.GetTimer().GetPassTimings().size() == 3);
    CHECK(fixture.GetDevice().GetDebugMessageCount() == 0);
}
