#include <algorithm>
#include <cstdint>

#include <doctest/doctest.h>

#include "RenderGraph/RenderGraph.h"

namespace
{
    namespace Rg = SDEngine::RenderGraph;
    using Rg::RenderGraphBuilder;
    using Rg::RenderGraphContext;
    using Rg::TextureHandle;
    using SDEngine::RenderHardwareInterface::Format;

    constexpr Rg::TextureDesc SMALL = {.width = 8, .height = 8, .format = Format::Rgba8Unorm};
    constexpr Rg::ImportedTextureDesc OUTPUT_DESC = {.width = 8, .height = 8, .format = Format::Rgba8Unorm};

    bool IsInExecutionList(const Rg::CompiledGraph& compiled, uint32_t pass)
    {
        const auto list = compiled.GetExecutionList();
        return std::ranges::find(list, pass) != list.end();
    }

    // 作るリソースの一覧に、記述子の大きさが width のものがあるか。
    bool HasTransientWidth(const Rg::CompiledGraph& compiled, uint32_t width)
    {
        return std::ranges::any_of(compiled.transient_descs,
                                   [width](const Rg::TextureDesc& desc) { return desc.width == width; });
    }
}

TEST_CASE("a dummy pass whose output nobody uses is culled and not in the execution list")
{
    constexpr uint32_t A_PASS = 0;
    constexpr uint32_t DUMMY_PASS = 1;
    constexpr uint32_t B_PASS = 2;
    Rg::RenderGraph graph;
    TextureHandle x;
    TextureHandle d;
    graph.AddPass(
        "A",
        [&](RenderGraphBuilder& builder) {
            x = builder.Create("X", SMALL);
            builder.Write(x);
        },
        [](RenderGraphContext&) {});
    graph.AddPass(
        "Dummy",
        [&](RenderGraphBuilder& builder) {
            d = builder.Create("D", SMALL);
            builder.Write(d);
        },
        [](RenderGraphContext&) {});
    const TextureHandle output = graph.ImportTexture("Output", OUTPUT_DESC);
    graph.AddPass(
        "B",
        [&](RenderGraphBuilder& builder) {
            builder.Read(x);
            builder.Write(output);
        },
        [](RenderGraphContext&) {});

    graph.Compile();
    const auto& compiled = graph.GetCompiledGraph();
    CHECK(compiled.IsCulled(DUMMY_PASS));
    CHECK_FALSE(IsInExecutionList(compiled, DUMMY_PASS));
    CHECK_FALSE(compiled.IsCulled(A_PASS));
    CHECK_FALSE(compiled.IsCulled(B_PASS));
    CHECK(IsInExecutionList(compiled, A_PASS));
    CHECK(IsInExecutionList(compiled, B_PASS));
    CHECK(compiled.GetExecutionList().size() == 2);
}

TEST_CASE("a chain of passes that only feeds a culled pass is culled as a whole")
{
    Rg::RenderGraph graph;
    TextureHandle a;
    TextureHandle b;
    TextureHandle c;
    graph.AddPass(
        "P1",
        [&](RenderGraphBuilder& builder) {
            a = builder.Create("A", SMALL);
            builder.Write(a);
        },
        [](RenderGraphContext&) {});
    graph.AddPass(
        "P2",
        [&](RenderGraphBuilder& builder) {
            builder.Read(a);
            b = builder.Create("B", SMALL);
            builder.Write(b);
        },
        [](RenderGraphContext&) {});
    graph.AddPass(
        "Dummy",
        [&](RenderGraphBuilder& builder) {
            builder.Read(b);
            c = builder.Create("C", SMALL);
            builder.Write(c);
        },
        [](RenderGraphContext&) {});

    graph.Compile();
    const auto& compiled = graph.GetCompiledGraph();
    CHECK(compiled.IsCulled(0));
    CHECK(compiled.IsCulled(1));
    CHECK(compiled.IsCulled(2));
    CHECK(compiled.GetExecutionList().empty());
}

TEST_CASE("a resource created only by culled passes is not allocated")
{
    Rg::RenderGraph graph;
    TextureHandle x;
    TextureHandle d;
    graph.AddPass(
        "A",
        [&](RenderGraphBuilder& builder) {
            x = builder.Create("X", {.width = 8, .height = 8, .format = Format::Rgba8Unorm});
            builder.Write(x);
        },
        [](RenderGraphContext&) {});
    graph.AddPass(
        "Dummy",
        [&](RenderGraphBuilder& builder) {
            d = builder.Create("D", {.width = 16, .height = 16, .format = Format::Rgba8Unorm});
            builder.Write(d);
        },
        [](RenderGraphContext&) {});
    const TextureHandle output = graph.ImportTexture("Output", OUTPUT_DESC);
    graph.AddPass(
        "B",
        [&](RenderGraphBuilder& builder) {
            builder.Read(x);
            builder.Write(output);
        },
        [](RenderGraphContext&) {});

    const auto& compiled = graph.Compile();
    // 作るリソースの一覧には X（幅 8）だけが入り、D（幅 16）は入らない。
    CHECK(compiled.transient_descs.size() == 1);
    CHECK(HasTransientWidth(compiled, 8));
    CHECK_FALSE(HasTransientWidth(compiled, 16));
    CHECK(compiled.transient_index_of_resource[x.index] != Rg::CompiledGraph::NO_TRANSIENT);
    CHECK(compiled.transient_index_of_resource[d.index] == Rg::CompiledGraph::NO_TRANSIENT);
    // カリングされたパスのバリアも計画に入らない（D は使われないので、遷移が 1 つも無い）。
    for (const Rg::PlannedBarrier& barrier : compiled.barriers)
    {
        CHECK(barrier.resource.index != d.index);
    }
}

TEST_CASE("a pass marked AllowPassCulling(false) is kept even without outputs")
{
    Rg::RenderGraph graph;
    TextureHandle x;
    graph.AddPass(
        "A",
        [&](RenderGraphBuilder& builder) {
            x = builder.Create("X", SMALL);
            builder.Write(x);
        },
        [](RenderGraphContext&) {});
    graph.AddPass(
        "Readback",
        [&](RenderGraphBuilder& builder) {
            builder.Read(x);
            builder.AllowPassCulling(false);
        },
        [](RenderGraphContext&) {});

    graph.Compile();
    const auto& compiled = graph.GetCompiledGraph();
    CHECK_FALSE(compiled.IsCulled(0));
    CHECK_FALSE(compiled.IsCulled(1));
    CHECK(compiled.GetExecutionList().size() == 2);
}

TEST_CASE("without any root every pass is culled")
{
    Rg::RenderGraph graph;
    TextureHandle x;
    graph.AddPass(
        "A",
        [&](RenderGraphBuilder& builder) {
            x = builder.Create("X", SMALL);
            builder.Write(x);
        },
        [](RenderGraphContext&) {});
    graph.AddPass("B", [&](RenderGraphBuilder& builder) { builder.Read(x); }, [](RenderGraphContext&) {});

    const auto& compiled = graph.Compile();
    CHECK(compiled.GetExecutionList().empty());
    CHECK(compiled.transient_descs.empty());
    CHECK(compiled.barriers.empty());
}

TEST_CASE("culling is recomputed after Reset and the lists keep working across frames")
{
    Rg::RenderGraph graph;
    for (uint32_t frame = 0; frame < 3; ++frame)
    {
        graph.Reset();
        graph.AddPass(
            "Dummy", [&](RenderGraphBuilder& builder) { builder.Write(builder.Create("D", SMALL)); },
            [](RenderGraphContext&) {});
        const TextureHandle output = graph.ImportTexture("Output", OUTPUT_DESC);
        graph.AddPass("Root", [&](RenderGraphBuilder& builder) { builder.Write(output); }, [](RenderGraphContext&) {});
        graph.Compile();
        const auto& compiled = graph.GetCompiledGraph();
        CHECK(compiled.IsCulled(0));
        CHECK_FALSE(compiled.IsCulled(1));
        CHECK(compiled.GetExecutionList().size() == 1);
    }
}

TEST_CASE("a pass that writes a transient before another writer of the same resource is not culled")
{
    constexpr uint32_t A_PASS = 0;
    constexpr uint32_t B_PASS = 1;
    constexpr uint32_t C_PASS = 2;
    Rg::RenderGraph graph;
    TextureHandle depth;
    graph.AddPass(
        "A",
        [&](RenderGraphBuilder& builder) {
            depth = builder.Create("Depth", SMALL);
            builder.Write(depth);
        },
        [](RenderGraphContext&) {});
    graph.AddPass("B", [&](RenderGraphBuilder& builder) { builder.Write(depth); }, [](RenderGraphContext&) {});
    const TextureHandle output = graph.ImportTexture("Output", OUTPUT_DESC);
    graph.AddPass(
        "C",
        [&](RenderGraphBuilder& builder) {
            builder.Read(depth);
            builder.Write(output);
        },
        [](RenderGraphContext&) {});

    graph.Compile();
    const auto& compiled = graph.GetCompiledGraph();
    CHECK_FALSE(compiled.IsCulled(A_PASS));
    CHECK_FALSE(compiled.IsCulled(B_PASS));
    CHECK_FALSE(compiled.IsCulled(C_PASS));
    CHECK(compiled.GetExecutionList().size() == 3);
}
