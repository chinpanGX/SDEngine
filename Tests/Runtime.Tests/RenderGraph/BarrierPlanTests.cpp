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
    using SDEngine::RenderHardwareInterface::ResourceState;

    constexpr Rg::TextureDesc SMALL = {.width = 8, .height = 8, .format = Format::Rgba8Unorm};

    // pass_order の position 番目のパスの前のバリア。
    std::span<const Rg::PlannedBarrier> BarriersBefore(const Rg::CompiledGraph& compiled, uint32_t position)
    {
        const Rg::BarrierRange range = compiled.pass_barrier_ranges[position];
        return std::span<const Rg::PlannedBarrier>(compiled.barriers).subspan(range.first, range.count);
    }

    std::span<const Rg::PlannedBarrier> FinalBarriers(const Rg::CompiledGraph& compiled)
    {
        const Rg::BarrierRange range = compiled.final_barrier_range;
        return std::span<const Rg::PlannedBarrier>(compiled.barriers).subspan(range.first, range.count);
    }
}

TEST_CASE("a texture written as a render target and then read gets RenderTarget -> ShaderResource before the reader")
{
    Rg::RenderGraph graph;
    TextureHandle t;
    graph.AddPass(
        "A",
        [&](RenderGraphBuilder& builder) {
            t = builder.Create("T", SMALL);
            builder.Write(t);
        },
        [](RenderGraphContext&) {});
    graph.AddPass(
        "B",
        [&](RenderGraphBuilder& builder) {
            builder.Read(t);
            builder.AllowPassCulling(false);
        },
        [](RenderGraphContext&) {});

    const Rg::CompiledGraph& compiled = graph.Compile();
    REQUIRE(compiled.pass_barrier_ranges.size() == 2);
    // 作ったときの状態が RenderTarget なので、A の前には要らない。
    CHECK(BarriersBefore(compiled, 0).empty());
    REQUIRE(BarriersBefore(compiled, 1).size() == 1);
    const Rg::PlannedBarrier barrier = BarriersBefore(compiled, 1)[0];
    CHECK(barrier.resource == t);
    CHECK(barrier.before == ResourceState::RenderTarget);
    CHECK(barrier.after == ResourceState::PixelShaderResource);
    // 次のフレームにそのまま使われるので、フレームの終わりに作ったときの状態へ戻す。
    REQUIRE(FinalBarriers(compiled).size() == 1);
    CHECK(FinalBarriers(compiled)[0].resource == t);
    CHECK(FinalBarriers(compiled)[0].before == ResourceState::PixelShaderResource);
    CHECK(FinalBarriers(compiled)[0].after == ResourceState::RenderTarget);
}

TEST_CASE("a texture first used as a copy destination gets a transition from its creation state")
{
    Rg::RenderGraph graph;
    TextureHandle t;
    graph.AddPass(
        "A",
        [&](RenderGraphBuilder& builder) {
            t = builder.Create("T", SMALL);
            builder.Write(t, Rg::Access::CopyDest);
            builder.AllowPassCulling(false);
        },
        [](RenderGraphContext&) {});

    const Rg::CompiledGraph& compiled = graph.Compile();
    REQUIRE(BarriersBefore(compiled, 0).size() == 1);
    CHECK(BarriersBefore(compiled, 0)[0].before == ResourceState::RenderTarget);
    CHECK(BarriersBefore(compiled, 0)[0].after == ResourceState::CopyDest);
    REQUIRE(FinalBarriers(compiled).size() == 1);
    CHECK(FinalBarriers(compiled)[0].before == ResourceState::CopyDest);
    CHECK(FinalBarriers(compiled)[0].after == ResourceState::RenderTarget);
}

TEST_CASE("no barrier is emitted when the state does not change")
{
    Rg::RenderGraph graph;
    TextureHandle t;
    graph.AddPass(
        "A",
        [&](RenderGraphBuilder& builder) {
            t = builder.Create("T", SMALL);
            builder.Write(t);
        },
        [](RenderGraphContext&) {});
    graph.AddPass(
        "B",
        [&](RenderGraphBuilder& builder) {
            builder.Read(t);
            builder.AllowPassCulling(false);
        },
        [](RenderGraphContext&) {});
    graph.AddPass(
        "C",
        [&](RenderGraphBuilder& builder) {
            builder.Read(t);
            builder.AllowPassCulling(false);
        },
        [](RenderGraphContext&) {});

    const Rg::CompiledGraph& compiled = graph.Compile();
    CHECK(BarriersBefore(compiled, 1).size() == 1);
    CHECK(BarriersBefore(compiled, 2).empty());
}

TEST_CASE("an imported texture starts in its initial state and returns to its final state")
{
    Rg::RenderGraph graph;
    const TextureHandle t = graph.ImportTexture("T", {.width = 8,
                                                      .height = 8,
                                                      .format = Format::Rgba8Unorm,
                                                      .initial_state = ResourceState::Common,
                                                      .final_state = ResourceState::Present});
    graph.AddPass("A", [&](RenderGraphBuilder& builder) { builder.Write(t); }, [](RenderGraphContext&) {});

    const Rg::CompiledGraph& compiled = graph.Compile();
    REQUIRE(BarriersBefore(compiled, 0).size() == 1);
    CHECK(BarriersBefore(compiled, 0)[0].before == ResourceState::Common);
    CHECK(BarriersBefore(compiled, 0)[0].after == ResourceState::RenderTarget);
    REQUIRE(FinalBarriers(compiled).size() == 1);
    CHECK(FinalBarriers(compiled)[0].resource == t);
    CHECK(FinalBarriers(compiled)[0].before == ResourceState::RenderTarget);
    CHECK(FinalBarriers(compiled)[0].after == ResourceState::Present);
}

TEST_CASE("an imported texture that ends in its final state needs no final barrier")
{
    Rg::RenderGraph graph;
    const TextureHandle t = graph.ImportTexture("T", {.width = 8,
                                                      .height = 8,
                                                      .format = Format::Rgba8Unorm,
                                                      .initial_state = ResourceState::RenderTarget,
                                                      .final_state = ResourceState::RenderTarget});
    graph.AddPass("A", [&](RenderGraphBuilder& builder) { builder.Write(t); }, [](RenderGraphContext&) {});

    const Rg::CompiledGraph& compiled = graph.Compile();
    CHECK(BarriersBefore(compiled, 0).empty());
    CHECK(FinalBarriers(compiled).empty());
}
