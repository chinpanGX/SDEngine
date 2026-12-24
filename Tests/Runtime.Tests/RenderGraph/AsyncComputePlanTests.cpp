#include <array>
#include <cstdint>
#include <span>

#include <doctest/doctest.h>

#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/RenderGraphCompiler.h"

namespace
{
    namespace Rg = SDEngine::RenderGraph;
    using Rg::QueueType;
    using Rg::RenderGraphBuilder;
    using Rg::RenderGraphContext;
    using Rg::TextureHandle;
    using SDEngine::RenderHardwareInterface::BarrierMode;
    using SDEngine::RenderHardwareInterface::Format;
    using SDEngine::RenderHardwareInterface::ResourceState;

    constexpr Rg::TextureDesc DEPTH_DESC = {.width = 8, .height = 8, .format = Format::D32Float};
    constexpr Rg::TextureDesc COLOR_DESC = {.width = 8, .height = 8, .format = Format::Rgba8Unorm};

    struct AsyncComputeGraph
    {
        TextureHandle depth;
        TextureHandle ao;
        TextureHandle output;
    };

    namespace Tests
    {
        // Depth（Graphics）→ Gtao（Compute。Depth を読み AO に書く）→ Lighting（Graphics。AO を読む）→ 出力。
        AsyncComputeGraph BuildAsyncComputeGraph(Rg::RenderGraph& graph)
        {
            AsyncComputeGraph handles;
            handles.output = graph.ImportTexture("Output", {.width = 8,
                                                            .height = 8,
                                                            .format = Format::Rgba8Unorm,
                                                            .initial_state = ResourceState::RenderTarget,
                                                            .final_state = ResourceState::RenderTarget});
            graph.AddPass(
                "Depth",
                [&](RenderGraphBuilder& builder) {
                    handles.depth = builder.Create("Depth", DEPTH_DESC);
                    builder.Write(handles.depth, Rg::Access::DepthWrite);
                },
                [](RenderGraphContext&) {});
            graph.AddPass(
                "Gtao",
                [&](RenderGraphBuilder& builder) {
                    builder.SetQueue(QueueType::Compute);
                    builder.Read(handles.depth, Rg::Access::ComputeShaderRead);
                    handles.ao = builder.Create("AO", COLOR_DESC);
                    builder.Write(handles.ao, Rg::Access::UnorderedAccess);
                },
                [](RenderGraphContext&) {});
            graph.AddPass(
                "Lighting",
                [&](RenderGraphBuilder& builder) {
                    builder.Read(handles.ao);
                    builder.Write(handles.output);
                },
                [](RenderGraphContext&) {});
            return handles;
        }
    }

    std::span<const Rg::PlannedBarrier> BarriersBefore(const Rg::CompiledGraph& compiled, uint32_t position)
    {
        const Rg::BarrierRange range = compiled.pass_barrier_ranges[position];
        return std::span<const Rg::PlannedBarrier>(compiled.barriers).subspan(range.first, range.count);
    }
}

TEST_CASE("a compute pass between graphics passes gets one signal and one wait on each side")
{
    Rg::RenderGraph graph;
    Tests::BuildAsyncComputeGraph(graph);

    const Rg::CompiledGraph& compiled = graph.Compile();
    REQUIRE(compiled.queue_syncs.size() == 2);
    CHECK(compiled.queue_syncs[0].signal_queue == QueueType::Graphics);
    CHECK(compiled.queue_syncs[0].wait_queue == QueueType::Compute);
    CHECK(compiled.queue_syncs[1].signal_queue == QueueType::Compute);
    CHECK(compiled.queue_syncs[1].wait_queue == QueueType::Graphics);
}

TEST_CASE("disabling async compute plans every pass on the graphics queue without syncs")
{
    Rg::RenderGraph graph;
    graph.SetAsyncComputeEnabled(false);
    Tests::BuildAsyncComputeGraph(graph);

    const Rg::CompiledGraph& compiled = graph.Compile();
    CHECK(compiled.queue_syncs.empty());
    const Rg::RenderGraphSnapshot snapshot = graph.CaptureSnapshot();
    REQUIRE(snapshot.passes.size() == 3);
    for (const Rg::PassInfo& pass : snapshot.passes)
    {
        CHECK(pass.queue == QueueType::Graphics);
    }
}

TEST_CASE("resources crossing to the compute queue are left in a state the compute queue accepts")
{
    Rg::RenderGraph graph;
    const AsyncComputeGraph handles = Tests::BuildAsyncComputeGraph(graph);

    const Rg::CompiledGraph& compiled = graph.Compile();
    REQUIRE(compiled.pass_order.size() == 3);
    // Gtao の前の遷移は、Graphics の側で出す。深度は、ピクセル以外のシェーダから読む状態にする。
    bool depth_transitioned = false;
    for (const Rg::PlannedBarrier& barrier : BarriersBefore(compiled, 1))
    {
        if (barrier.resource == handles.depth)
        {
            CHECK(barrier.before == ResourceState::DepthWrite);
            CHECK(barrier.after == ResourceState::NonPixelShaderResource);
            depth_transitioned = true;
        }
        // Compute のキューが受け付けない状態を、Compute のパスで使わない。
        CHECK(barrier.after != ResourceState::PixelShaderResource);
        CHECK(barrier.after != ResourceState::AllShaderResource);
        CHECK(barrier.after != ResourceState::RenderTarget);
        CHECK(barrier.after != ResourceState::DepthWrite);
        CHECK(barrier.after != ResourceState::DepthRead);
    }
    CHECK(depth_transitioned);
    // Gtao の前の遷移は、Graphics が出してから Compute が待つ（最初の同期は Gtao の位置で Graphics が出す）。
    REQUIRE_FALSE(compiled.queue_syncs.empty());
    CHECK(compiled.queue_syncs[0].signal_position == 1);
    CHECK(compiled.queue_syncs[0].wait_position == 1);
    // Lighting は、Compute の Gtao が終えてから AO を読む。
    REQUIRE(compiled.queue_syncs.size() == 2);
    CHECK(compiled.queue_syncs[1].signal_position == 1);
    CHECK(compiled.queue_syncs[1].wait_position == 2);
}

TEST_CASE("a compute pass without declarations waits for the graphics queue and the next graphics pass waits for it")
{
    // 読み書きを宣言しないパス（グラフの外のバッファを使う）は、前後の別のキューのパスと順番を守る。
    Rg::RenderGraph graph;
    TextureHandle output = graph.ImportTexture("Output", {.width = 8,
                                                          .height = 8,
                                                          .format = Format::Rgba8Unorm,
                                                          .initial_state = ResourceState::RenderTarget,
                                                          .final_state = ResourceState::RenderTarget});
    graph.AddPass(
        "Gather", [](RenderGraphBuilder& builder) { builder.AllowPassCulling(false); }, [](RenderGraphContext&) {});
    graph.AddPass(
        "Update",
        [](RenderGraphBuilder& builder) {
            builder.SetQueue(QueueType::Compute);
            builder.AllowPassCulling(false);
        },
        [](RenderGraphContext&) {});
    graph.AddPass("Resolve", [&](RenderGraphBuilder& builder) { builder.Write(output); }, [](RenderGraphContext&) {});

    const Rg::CompiledGraph& compiled = graph.Compile();
    REQUIRE(compiled.queue_syncs.size() == 2);
    CHECK(compiled.queue_syncs[0].signal_queue == QueueType::Graphics);
    CHECK(compiled.queue_syncs[0].signal_position == 0);
    CHECK(compiled.queue_syncs[0].wait_position == 1);
    CHECK(compiled.queue_syncs[1].signal_queue == QueueType::Compute);
    CHECK(compiled.queue_syncs[1].signal_position == 1);
    CHECK(compiled.queue_syncs[1].wait_position == 2);
}

TEST_CASE("the graphics queue waits for a trailing compute pass before the end of the frame")
{
    Rg::RenderGraph graph;
    TextureHandle t;
    graph.AddPass(
        "Draw",
        [&](RenderGraphBuilder& builder) {
            t = builder.Create("T", COLOR_DESC);
            builder.Write(t);
        },
        [](RenderGraphContext&) {});
    graph.AddPass(
        "Readback",
        [&](RenderGraphBuilder& builder) {
            builder.SetQueue(QueueType::Compute);
            builder.Read(t, Rg::Access::ComputeShaderRead);
            builder.AllowPassCulling(false);
        },
        [](RenderGraphContext&) {});

    const Rg::CompiledGraph& compiled = graph.Compile();
    REQUIRE(compiled.queue_syncs.size() == 2);
    // 最後の同期は、フレームの終わり（実行するパスの数の位置）で Graphics が待つ。
    CHECK(compiled.queue_syncs[1].signal_queue == QueueType::Compute);
    CHECK(compiled.queue_syncs[1].wait_queue == QueueType::Graphics);
    CHECK(compiled.queue_syncs[1].wait_position == compiled.pass_order.size());
}

namespace
{
    namespace Tests
    {
        struct SharedReadGraph
        {
            TextureHandle depth;
            TextureHandle samples;
        };

        // Depth（Graphics）→ Gtao（Compute。Depth を読む）→ Gather（Graphics。Depth を gather_access で読み、Samples に
        // 書く）。Samples は取り込む（一時リソースのエイリアスの待ちを、同期に混ぜない）。
        SharedReadGraph BuildSharedReadGraph(Rg::RenderGraph& graph, Rg::Access gather_access)
        {
            SharedReadGraph handles;
            handles.samples = graph.ImportTexture("Samples", {.width = 8,
                                                              .height = 8,
                                                              .format = Format::Rgba8Unorm,
                                                              .initial_state = ResourceState::UnorderedAccess,
                                                              .final_state = ResourceState::UnorderedAccess});
            graph.AddPass(
                "Depth",
                [&](RenderGraphBuilder& builder) {
                    handles.depth = builder.Create("Depth", DEPTH_DESC);
                    builder.Write(handles.depth, Rg::Access::DepthWrite);
                },
                [](RenderGraphContext&) {});
            graph.AddPass(
                "Gtao",
                [&](RenderGraphBuilder& builder) {
                    builder.SetQueue(QueueType::Compute);
                    builder.Read(handles.depth, Rg::Access::ComputeShaderRead);
                    builder.AllowPassCulling(false);
                },
                [](RenderGraphContext&) {});
            graph.AddPass(
                "Gather",
                [&, gather_access](RenderGraphBuilder& builder) {
                    builder.Read(handles.depth, gather_access);
                    builder.Write(handles.samples, Rg::Access::UnorderedAccess);
                    builder.AllowPassCulling(false);
                },
                [](RenderGraphContext&) {});
            return handles;
        }

        // Graphics が position で待つ同期の、相手（Compute）の位置。無ければ -1。
        int64_t GraphicsWaitAt(const Rg::CompiledGraph& compiled, uint32_t position)
        {
            for (const Rg::QueueSync& sync : compiled.queue_syncs)
            {
                if (sync.wait_queue == QueueType::Graphics && sync.wait_position == position)
                {
                    return sync.signal_position;
                }
            }
            return -1;
        }

        // Compute が position で待つ同期の、相手（Graphics）の位置。無ければ -1。
        int64_t ComputeWaitAt(const Rg::CompiledGraph& compiled, uint32_t position)
        {
            for (const Rg::QueueSync& sync : compiled.queue_syncs)
            {
                if (sync.wait_queue == QueueType::Compute && sync.wait_position == position)
                {
                    return sync.signal_position;
                }
            }
            return -1;
        }
    }
}

TEST_CASE("a graphics pass that reads what a compute pass only reads does not wait for the compute pass")
{
    // 両方のキューが同じリソースを読むだけなら、Graphics を止めない（止めると、2 つのキューが重ならない）。
    // 読みの状態どうしの遷移を Compute の読みと重ねられるのは、Layout を変えない Enhanced Barriers のときだけ。
    Rg::RenderGraph graph;
    graph.SetBarrierMode(BarrierMode::Enhanced);
    Tests::BuildSharedReadGraph(graph, Rg::Access::ComputeShaderRead);

    const Rg::CompiledGraph& compiled = graph.Compile();
    REQUIRE(compiled.pass_order.size() == 3);
    CHECK(Tests::GraphicsWaitAt(compiled, 2) == -1);
    // フレームの終わりでは、Graphics が Compute を待つ。
    CHECK(Tests::GraphicsWaitAt(compiled, 3) == 1);
}

TEST_CASE("a graphics pass that reads in a pixel shader what a compute pass reads waits for the compute pass")
{
    // ピクセルシェーダの読みへの遷移は、Graphics のキューだけの状態に変える。Compute が読み終えるまで待つ。
    Rg::RenderGraph graph;
    Tests::BuildSharedReadGraph(graph, Rg::Access::ShaderRead);

    const Rg::CompiledGraph& compiled = graph.Compile();
    REQUIRE(compiled.pass_order.size() == 3);
    CHECK(Tests::GraphicsWaitAt(compiled, 2) == 1);
}

TEST_CASE("a graphics pass that writes what a compute pass reads waits for the compute pass after a shared read")
{
    // あいだに Graphics の読みが挟まっても、書きは Compute の読みを待つ。
    Rg::RenderGraph graph;
    graph.SetBarrierMode(BarrierMode::Enhanced);
    const Tests::SharedReadGraph handles = Tests::BuildSharedReadGraph(graph, Rg::Access::ComputeShaderRead);
    graph.AddPass(
        "Overwrite",
        [&](RenderGraphBuilder& builder) {
            builder.Write(handles.depth, Rg::Access::UnorderedAccess);
            builder.AllowPassCulling(false);
        },
        [](RenderGraphContext&) {});

    const Rg::CompiledGraph& compiled = graph.Compile();
    REQUIRE(compiled.pass_order.size() == 4);
    CHECK(Tests::GraphicsWaitAt(compiled, 2) == -1);
    CHECK(Tests::GraphicsWaitAt(compiled, 3) == 1);
}

TEST_CASE("a compute pass that reads without a barrier of its own waits for the graphics transition before it")
{
    // 同期の計画は、Compute の読みの位置に遷移があることに頼らない。Draw（Graphics。書く）→ Prepare（Graphics。位置 1
    // で、どちらのキューも読める状態へ遷移する）→ Gtao（Compute。同じ状態のまま読む）。Gtao が Draw だけを待つと、
    // 遷移が終わる前に読む。
    const TextureHandle depth{.index = 0};
    std::array<Rg::RenderPass, 3> passes;
    passes[0].writes.push_back({.handle = depth, .access = Rg::Access::DepthWrite});
    passes[1].reads.push_back({.handle = depth, .access = Rg::Access::ComputeShaderRead});
    passes[2].reads.push_back({.handle = depth, .access = Rg::Access::ComputeShaderRead});
    std::array<Rg::ResourceRecord, 1> resources;
    resources[0].is_imported = true;

    for (const BarrierMode mode : {BarrierMode::Legacy, BarrierMode::Enhanced})
    {
        CAPTURE(static_cast<int>(mode));
        Rg::CompiledGraph compiled;
        compiled.pass_order = {0, 1, 2};
        compiled.pass_queue = {QueueType::Graphics, QueueType::Graphics, QueueType::Compute};
        compiled.barriers = {
            {.resource = depth, .before = ResourceState::DepthWrite, .after = ResourceState::NonPixelShaderResource}};
        compiled.pass_barrier_ranges = {{.first = 0, .count = 0}, {.first = 0, .count = 1}, {.first = 1, .count = 0}};

        Rg::Detail::PlanQueueSyncs(passes, resources, compiled, mode);
        CHECK(Tests::ComputeWaitAt(compiled, 2) == 1);
    }
}

TEST_CASE("a compute pass waits for the graphics pass that read the same resource after the graphics write")
{
    // Draw（Graphics。書く）→ Prepare（Graphics。コンピュートシェーダで読む）→ Gtao（Compute。読む）。
    for (const BarrierMode mode : {BarrierMode::Legacy, BarrierMode::Enhanced})
    {
        CAPTURE(static_cast<int>(mode));
        Rg::RenderGraph graph;
        graph.SetBarrierMode(mode);
        TextureHandle depth;
        graph.AddPass(
            "Draw",
            [&](RenderGraphBuilder& builder) {
                depth = builder.Create("Depth", DEPTH_DESC);
                builder.Write(depth, Rg::Access::DepthWrite);
            },
            [](RenderGraphContext&) {});
        graph.AddPass(
            "Prepare",
            [&](RenderGraphBuilder& builder) {
                builder.Read(depth, Rg::Access::ComputeShaderRead);
                builder.AllowPassCulling(false);
            },
            [](RenderGraphContext&) {});
        graph.AddPass(
            "Gtao",
            [&](RenderGraphBuilder& builder) {
                builder.SetQueue(QueueType::Compute);
                builder.Read(depth, Rg::Access::ComputeShaderRead);
                builder.AllowPassCulling(false);
            },
            [](RenderGraphContext&) {});

        const Rg::CompiledGraph& compiled = graph.Compile();
        REQUIRE(compiled.pass_order.size() == 3);
        CHECK(Tests::ComputeWaitAt(compiled, 2) >= 1);
    }
}

TEST_CASE("with legacy barriers a graphics pass that changes the read state waits for the compute pass that reads")
{
    // 従来のバリアでは、Compute のキューは、ピクセルシェーダの読みを含む状態のリソースを使えない。Compute が読み終える
    // まで、Graphics は状態を変えない。
    Rg::RenderGraph graph;
    graph.SetBarrierMode(BarrierMode::Legacy);
    Tests::BuildSharedReadGraph(graph, Rg::Access::ComputeShaderRead);

    const Rg::CompiledGraph& compiled = graph.Compile();
    REQUIRE(compiled.pass_order.size() == 3);
    CHECK(Tests::GraphicsWaitAt(compiled, 2) == 1);
}
