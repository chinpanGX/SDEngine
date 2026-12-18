#include <algorithm>
#include <cstdint>
#include <span>
#include <string_view>

#include <doctest/doctest.h>

#include "RenderGraph/RenderGraph.h"

namespace
{
    namespace Rg = SDEngine::RenderGraph;
    using Rg::Access;
    using Rg::AccessKind;
    using Rg::BufferHandle;
    using Rg::QueueType;
    using Rg::RenderGraphBuilder;
    using Rg::RenderGraphContext;
    using Rg::TextureHandle;
    using SDEngine::RenderHardwareInterface::ResourceState;

    // wait_queue が signal_queue の仕事を待つ同期の数。
    uint32_t CountSyncs(const Rg::CompiledGraph& compiled, QueueType wait_queue, QueueType signal_queue)
    {
        return static_cast<uint32_t>(std::ranges::count_if(compiled.queue_syncs, [&](const Rg::QueueSync& sync) {
            return sync.wait_queue == wait_queue && sync.signal_queue == signal_queue;
        }));
    }

    std::span<const Rg::PlannedBarrier> BarriersBefore(const Rg::CompiledGraph& compiled, uint32_t position)
    {
        const Rg::BarrierRange range = compiled.pass_barrier_ranges[position];
        return std::span<const Rg::PlannedBarrier>(compiled.barriers).subspan(range.first, range.count);
    }

    bool HasAccess(const Rg::RenderGraphSnapshot& snapshot, std::string_view pass, std::string_view resource,
                   AccessKind kind)
    {
        return std::ranges::any_of(snapshot.accesses, [&](const Rg::AccessInfo& access) {
            return access.pass == pass && access.resource == resource && access.kind == kind;
        });
    }
}

TEST_CASE("RenderGraph: Compute が書いたバッファを Graphics が読むと、同期が 1 組入る")
{
    Rg::RenderGraph graph;
    const BufferHandle cache = graph.ImportBuffer("Cache", {});
    graph.AddPass(
        "Write",
        [&](RenderGraphBuilder& builder) {
            builder.Write(cache, Access::UnorderedAccess);
            builder.SetQueue(QueueType::Compute);
        },
        [](RenderGraphContext&) {});
    graph.AddPass(
        "Read",
        [&](RenderGraphBuilder& builder) {
            builder.Read(cache, Access::ComputeShaderRead);
            builder.AllowPassCulling(false);
        },
        [](RenderGraphContext&) {});

    const Rg::CompiledGraph& compiled = graph.Compile();
    CHECK(CountSyncs(compiled, QueueType::Graphics, QueueType::Compute) == 1);
    // Read（位置 1）の前に、Write（位置 0）が終わるのを待つ。
    const auto wait = std::ranges::find(compiled.queue_syncs, QueueType::Graphics, &Rg::QueueSync::wait_queue);
    REQUIRE(wait != compiled.queue_syncs.end());
    CHECK(wait->signal_position == 0);
    CHECK(wait->wait_position == 1);
}

TEST_CASE("RenderGraph: バッファに触れない宣言済みの Graphics のパスは、Compute を待たない")
{
    Rg::RenderGraph graph;
    const BufferHandle cache = graph.ImportBuffer("Cache", {});
    const TextureHandle output = graph.ImportTexture("Output", {.width = 8, .height = 8});
    graph.AddPass(
        "UpdateCache",
        [&](RenderGraphBuilder& builder) {
            builder.Write(cache, Access::UnorderedAccess);
            builder.SetQueue(QueueType::Compute);
        },
        [](RenderGraphContext&) {});
    graph.AddPass("Draw", [&](RenderGraphBuilder& builder) { builder.Write(output); }, [](RenderGraphContext&) {});

    const Rg::CompiledGraph& compiled = graph.Compile();
    REQUIRE(compiled.pass_order.size() == 2);
    // Draw（位置 1）の前に、Graphics が Compute を待つ同期が無い。待つのは、フレームの終わりの合流だけ。
    for (const Rg::QueueSync& sync : compiled.queue_syncs)
    {
        if (sync.wait_queue == QueueType::Graphics)
        {
            CHECK(sync.wait_position == 2);
        }
    }
    CHECK(CountSyncs(compiled, QueueType::Graphics, QueueType::Compute) == 1);
}

TEST_CASE("RenderGraph: バッファのバリアの計画が、宣言と合う")
{
    Rg::RenderGraph graph;
    const BufferHandle cache =
        graph.ImportBuffer("Cache", {.initial_state = ResourceState::Common, .final_state = ResourceState::Common});
    graph.AddPass(
        "Write", [&](RenderGraphBuilder& builder) { builder.Write(cache, Access::UnorderedAccess); },
        [](RenderGraphContext&) {});
    graph.AddPass(
        "Read",
        [&](RenderGraphBuilder& builder) {
            builder.Read(cache, Access::ComputeShaderRead);
            builder.AllowPassCulling(false);
        },
        [](RenderGraphContext&) {});

    const Rg::CompiledGraph& compiled = graph.Compile();
    REQUIRE(compiled.pass_order.size() == 2);
    const auto before_write = BarriersBefore(compiled, 0);
    REQUIRE(before_write.size() == 1);
    CHECK(before_write[0].resource.index == cache.index);
    CHECK(before_write[0].before == ResourceState::Common);
    CHECK(before_write[0].after == ResourceState::UnorderedAccess);
    // UAV に書いて、次のパスで読む。あいだの遷移は 1 つ。
    const auto before_read = BarriersBefore(compiled, 1);
    REQUIRE(before_read.size() == 1);
    CHECK(before_read[0].resource.index == cache.index);
    CHECK(before_read[0].before == ResourceState::UnorderedAccess);
    CHECK(before_read[0].after == ResourceState::AllShaderResource);
    // 最後に、記述子の final_state へ戻す。
    REQUIRE(compiled.final_barrier_range.count == 1);
    const Rg::PlannedBarrier& last = compiled.barriers[compiled.final_barrier_range.first];
    CHECK(last.resource.index == cache.index);
    CHECK(last.after == ResourceState::Common);
}

TEST_CASE("RenderGraph: TLAS の構築と読みのあいだに、UAV のバリアを 1 つだけ計画する")
{
    Rg::RenderGraph graph;
    const BufferHandle tlas = graph.ImportAccelerationStructure("SceneTlas");
    graph.AddPass(
        "BuildTlas", [&](RenderGraphBuilder& builder) { builder.Write(tlas, Access::AccelerationStructureWrite); },
        [](RenderGraphContext&) {});
    for (const std::string_view name : {std::string_view("TraceA"), std::string_view("TraceB")})
    {
        graph.AddPass(
            name,
            [&](RenderGraphBuilder& builder) {
                builder.Read(tlas, Access::AccelerationStructureRead);
                builder.AllowPassCulling(false);
            },
            [](RenderGraphContext&) {});
    }

    const Rg::CompiledGraph& compiled = graph.Compile();
    REQUIRE(compiled.pass_order.size() == 3);
    CHECK(BarriersBefore(compiled, 0).empty());
    const auto before_first_read = BarriersBefore(compiled, 1);
    REQUIRE(before_first_read.size() == 1);
    CHECK(before_first_read[0].resource.index == tlas.index);
    CHECK(before_first_read[0].IsUavBarrier());
    CHECK(BarriersBefore(compiled, 2).empty());
    // TLAS は状態を変えないので、最後に戻す遷移も無い。
    CHECK(compiled.final_barrier_range.count == 0);
}

TEST_CASE("RenderGraph: スナップショットに、取り込んだバッファと TLAS が入る")
{
    Rg::RenderGraph graph;
    const BufferHandle cache = graph.ImportBuffer("Cache", {});
    const BufferHandle tlas = graph.ImportAccelerationStructure("SceneTlas");
    graph.AddPass(
        "BuildTlas", [&](RenderGraphBuilder& builder) { builder.Write(tlas, Access::AccelerationStructureWrite); },
        [](RenderGraphContext&) {});
    graph.AddPass(
        "Trace",
        [&](RenderGraphBuilder& builder) {
            builder.Read(tlas, Access::AccelerationStructureRead);
            builder.Write(cache, Access::UnorderedAccess);
        },
        [](RenderGraphContext&) {});
    graph.Compile();

    const Rg::RenderGraphSnapshot snapshot = graph.CaptureSnapshot();
    REQUIRE(snapshot.resources.size() == 2);
    CHECK(snapshot.resources[cache.index].name == "Cache");
    CHECK(snapshot.resources[cache.index].first_pass == "Trace");
    CHECK(snapshot.resources[cache.index].last_pass == "Trace");
    CHECK(snapshot.resources[tlas.index].name == "SceneTlas");
    CHECK(snapshot.resources[tlas.index].first_pass == "BuildTlas");
    CHECK(snapshot.resources[tlas.index].last_pass == "Trace");
    CHECK(snapshot.accesses.size() == 3);
    CHECK(HasAccess(snapshot, "BuildTlas", "SceneTlas", AccessKind::Write));
    CHECK(HasAccess(snapshot, "Trace", "SceneTlas", AccessKind::Read));
    CHECK(HasAccess(snapshot, "Trace", "Cache", AccessKind::ReadWrite));
}
