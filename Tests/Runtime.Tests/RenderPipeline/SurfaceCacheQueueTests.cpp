#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

#include <doctest/doctest.h>

#include "RenderGraph/RenderGraph.h"

// SCGI のキャッシュの更新の 4 つのパスのキューと、前後のグラフィックスのパスとの待ち合わせ（デバイス無し）。
namespace
{
    namespace Rg = SDEngine::RenderGraph;
    using Rg::QueueType;
    using Rg::RenderGraphBuilder;
    using Rg::RenderGraphContext;
    using Rg::TextureHandle;
    using SDEngine::RenderHardwareInterface::Format;
    using SDEngine::RenderHardwareInterface::ResourceState;

    constexpr std::array<const char*, 4> UPDATE_PASSES = {"SurfaceCacheAllocate", "SurfaceCacheSchedule",
                                                          "SurfaceCacheTrace", "SurfaceCacheEvict"};

    const Rg::PassInfo& FindPass(const Rg::RenderGraphSnapshot& snapshot, const std::string& name)
    {
        const auto found = std::ranges::find(snapshot.passes, name, &Rg::PassInfo::name);
        REQUIRE(found != snapshot.passes.end());
        return *found;
    }

    // 実行の順（pass_order）での位置。
    uint32_t FindPosition(const Rg::RenderGraph& graph, const Rg::CompiledGraph& compiled, const std::string& name)
    {
        const Rg::RenderGraphSnapshot snapshot = graph.CaptureSnapshot();
        const auto found = std::ranges::find(snapshot.passes, name, &Rg::PassInfo::name);
        REQUIRE(found != snapshot.passes.end());
        const auto index = static_cast<uint32_t>(found - snapshot.passes.begin());
        const auto position = std::ranges::find(compiled.pass_order, index);
        REQUIRE(position != compiled.pass_order.end());
        return static_cast<uint32_t>(position - compiled.pass_order.begin());
    }

    namespace Tests
    {
        // DeferredRenderer と同じ並び: GBuffer → GatherSamples（Graphics）→ SCGI の 4 つ（Compute）→ Resolve
        // （Graphics）→ 出力。SurfaceCache と SurfaceCacheResolver はデバイスを要るので、SurfaceCache::AddPasses と
        // 同じ名前、キュー、宣言のパスで置き換える。実物のキューは L2 の async-queues が確かめる。
        void BuildSurfaceCacheGraph(Rg::RenderGraph& graph)
        {
            const TextureHandle output = graph.ImportTexture("Output", {.width = 8,
                                                                        .height = 8,
                                                                        .format = Format::Rgba8Unorm,
                                                                        .initial_state = ResourceState::RenderTarget,
                                                                        .final_state = ResourceState::RenderTarget});
            TextureHandle depth;
            graph.AddPass(
                "GBuffer",
                [&](RenderGraphBuilder& builder) {
                    depth = builder.Create("Depth", {.width = 8, .height = 8, .format = Format::D32Float});
                    builder.Write(depth, Rg::Access::DepthWrite);
                },
                [](RenderGraphContext&) {});
            graph.AddPass(
                "SurfaceCacheGatherSamples",
                [&](RenderGraphBuilder& builder) {
                    builder.AllowPassCulling(false);
                    builder.Read(depth, Rg::Access::ComputeShaderRead);
                },
                [](RenderGraphContext&) {});
            for (const char* name : UPDATE_PASSES)
            {
                graph.AddPass(
                    name,
                    [](RenderGraphBuilder& builder) {
                        builder.AllowPassCulling(false);
                        builder.SetQueue(QueueType::Compute);
                    },
                    [](RenderGraphContext&) {});
            }
            graph.AddPass(
                "SurfaceCacheResolve", [&](RenderGraphBuilder& builder) { builder.Write(output); },
                [](RenderGraphContext&) {});
        }
    }
}

TEST_CASE("surface cache update passes run on the compute queue and resolve stays on graphics")
{
    Rg::RenderGraph graph;
    Tests::BuildSurfaceCacheGraph(graph);
    const Rg::CompiledGraph& compiled = graph.Compile();
    const Rg::RenderGraphSnapshot snapshot = graph.CaptureSnapshot();
    for (const char* name : UPDATE_PASSES)
    {
        const std::string pass_name = name;
        CAPTURE(pass_name);
        CHECK(FindPass(snapshot, name).queue == QueueType::Compute);
    }
    CHECK(FindPass(snapshot, "SurfaceCacheGatherSamples").queue == QueueType::Graphics);
    CHECK(FindPass(snapshot, "SurfaceCacheResolve").queue == QueueType::Graphics);
    // 4 つは登録の順に続けて動く（Allocate → Schedule → Trace → Evict）。
    const uint32_t allocate = FindPosition(graph, compiled, "SurfaceCacheAllocate");
    for (uint32_t i = 0; i < UPDATE_PASSES.size(); ++i)
    {
        CHECK(FindPosition(graph, compiled, UPDATE_PASSES[i]) == allocate + i);
    }
}

TEST_CASE("surface cache passes have a wait before allocate and a signal before resolve")
{
    Rg::RenderGraph graph;
    Tests::BuildSurfaceCacheGraph(graph);
    const Rg::CompiledGraph& compiled = graph.Compile();
    const uint32_t gather = FindPosition(graph, compiled, "SurfaceCacheGatherSamples");
    const uint32_t allocate = FindPosition(graph, compiled, "SurfaceCacheAllocate");
    const uint32_t evict = FindPosition(graph, compiled, "SurfaceCacheEvict");
    const uint32_t resolve = FindPosition(graph, compiled, "SurfaceCacheResolve");

    // Compute の 4 つの間には待ち合わせが無く、前後のグラフィックスとの 2 つだけ。
    REQUIRE(compiled.queue_syncs.size() == 2);
    CHECK(compiled.queue_syncs[0].signal_queue == QueueType::Graphics);
    CHECK(compiled.queue_syncs[0].wait_queue == QueueType::Compute);
    CHECK(compiled.queue_syncs[0].signal_position == gather);
    CHECK(compiled.queue_syncs[0].wait_position == allocate);
    CHECK(compiled.queue_syncs[1].signal_queue == QueueType::Compute);
    CHECK(compiled.queue_syncs[1].wait_queue == QueueType::Graphics);
    CHECK(compiled.queue_syncs[1].signal_position == evict);
    CHECK(compiled.queue_syncs[1].wait_position == resolve);
}

TEST_CASE("the persistent surface cache needs no transition before the compute passes")
{
    // キャッシュの本体のバッファはグラフの外で、いつも UnorderedAccess のまま持つ（UavBarrier だけ）。グラフの
    // 計画には、4 つのパスの前の遷移が無い（次のフレームの Allocate も遷移なしに読む）。
    Rg::RenderGraph graph;
    Tests::BuildSurfaceCacheGraph(graph);
    const Rg::CompiledGraph& compiled = graph.Compile();
    for (const char* name : UPDATE_PASSES)
    {
        const std::string pass_name = name;
        CAPTURE(pass_name);
        CHECK(compiled.pass_barrier_ranges[FindPosition(graph, compiled, name)].count == 0);
    }
}
