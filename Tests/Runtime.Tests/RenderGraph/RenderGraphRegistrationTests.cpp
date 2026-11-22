#include <cstdint>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "RenderGraph/RenderGraph.h"

namespace
{
    using SDEngine::RenderGraph::RenderGraphBuilder;
    using SDEngine::RenderGraph::RenderGraphContext;
    using SDEngine::RenderGraph::TextureHandle;
    using SDEngine::RenderHardwareInterface::Format;

    // 小さい文字列の最適化（SSO）に収まらない長さにして、確保が起きるようにする。
    constexpr const char* LONG_PASS_NAME_1 = "A pass name that is longer than the small string buffer 1";
    constexpr const char* LONG_PASS_NAME_2 = "A pass name that is longer than the small string buffer 2";
    constexpr const char* LONG_RESOURCE_NAME = "A resource name that is longer than the small string buffer";

    void RegisterTwoPasses(SDEngine::RenderGraph::RenderGraph& graph)
    {
        TextureHandle color;
        graph.AddPass(
            LONG_PASS_NAME_1,
            [&color](RenderGraphBuilder& builder) {
                color = builder.Create(LONG_RESOURCE_NAME, {.width = 64, .height = 64, .format = Format::Rgba8Unorm});
                builder.Write(color);
            },
            [](RenderGraphContext&) {});
        graph.AddPass(
            LONG_PASS_NAME_2,
            [&color](RenderGraphBuilder& builder) {
                builder.Read(color);
                builder.AllowPassCulling(false);
            },
            [](RenderGraphContext&) {});
    }
}

TEST_CASE("AddPass calls setup immediately and records the declared reads, writes and creates")
{
    SDEngine::RenderGraph::RenderGraph graph;
    TextureHandle color;
    uint32_t setup_calls = 0;
    graph.AddPass(
        "A",
        [&](RenderGraphBuilder& builder) {
            ++setup_calls;
            color = builder.Create("Color", {.width = 64, .height = 64, .format = Format::Rgba8Unorm});
            builder.Write(color);
        },
        [](RenderGraphContext&) {});
    graph.AddPass("B", [&](RenderGraphBuilder& builder) { builder.Read(color); }, [](RenderGraphContext&) {});

    CHECK(setup_calls == 1);
    CHECK(graph.GetPassCount() == 2);
    CHECK(graph.GetPass(1).reads.front().handle == color);
    CHECK(graph.GetPass(0).name == "A");
    CHECK(graph.GetPass(0).writes.front().handle == color);
    CHECK(graph.GetPass(0).creates.front() == color);
    CHECK(graph.GetResource(color).name == "Color");
    CHECK(graph.GetResource(color).desc.width == 64);
}

TEST_CASE("pass names reuse the previous frame's capacity")
{
    SDEngine::RenderGraph::RenderGraph graph;
    RegisterTwoPasses(graph);
    graph.Reset();

    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    RegisterTwoPasses(graph);
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();

    CHECK(after == before);
    CHECK(graph.GetPassCount() == 2);
    CHECK(graph.GetPass(0).name == LONG_PASS_NAME_1);
    CHECK(graph.GetPass(1).name == LONG_PASS_NAME_2);
}

TEST_CASE("an imported texture written by a pass is recorded as a root")
{
    SDEngine::RenderGraph::RenderGraph graph;
    const TextureHandle output =
        graph.ImportTexture("Output", {.width = 64, .height = 64, .format = Format::Rgba8Unorm});
    graph.AddPass(
        "WritesOutput", [&](RenderGraphBuilder& builder) { builder.Write(output); }, [](RenderGraphContext&) {});
    graph.AddPass(
        "NoCulling", [](RenderGraphBuilder& builder) { builder.AllowPassCulling(false); }, [](RenderGraphContext&) {});
    graph.AddPass("Plain", [&](RenderGraphBuilder& builder) { builder.Read(output); }, [](RenderGraphContext&) {});

    CHECK(graph.GetPass(0).is_root);
    CHECK(graph.GetPass(1).is_root);
    CHECK(graph.GetPass(1).allow_culling == false);
    CHECK_FALSE(graph.GetPass(2).is_root);

    const auto& compiled = graph.Compile();
    // Plain は出力を持たない（取り込んだリソースを読むだけ）ので、根に届かずカリングされる（FR-RG-03）。
    CHECK(compiled.pass_order.size() == 2);
    CHECK(compiled.IsCulled(2));
    CHECK(compiled.transient_descs.empty());
}

TEST_CASE("Compile lists the created resources and not the imported ones")
{
    SDEngine::RenderGraph::RenderGraph graph;
    const TextureHandle output =
        graph.ImportTexture("Output", {.width = 32, .height = 32, .format = Format::Rgba8Unorm});
    TextureHandle color;
    graph.AddPass(
        "Draw",
        [&](RenderGraphBuilder& builder) {
            color = builder.Create("Color", {.width = 16, .height = 8, .format = Format::Rgba8Unorm});
            builder.Write(color);
            builder.AllowPassCulling(false);
        },
        [](RenderGraphContext&) {});

    const auto& compiled = graph.Compile();
    REQUIRE(compiled.transient_descs.size() == 1);
    CHECK(compiled.transient_descs[0].width == 16);
    CHECK(compiled.transient_descs[0].height == 8);
    CHECK(compiled.transient_index_of_resource[output.index] == SDEngine::RenderGraph::CompiledGraph::NO_TRANSIENT);
    CHECK(compiled.transient_index_of_resource[color.index] == 0);
}
