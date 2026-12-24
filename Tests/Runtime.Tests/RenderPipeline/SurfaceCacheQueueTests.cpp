#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <string>

#include <doctest/doctest.h>

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/SurfaceCache/SurfaceCache.h"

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
    using SDEngine::RenderPipeline::SurfaceCache;
    using SDEngine::RenderPipeline::SurfaceCacheGraphResources;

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

    uint32_t CountAccesses(const Rg::RenderGraphSnapshot& snapshot, const std::string& pass)
    {
        return static_cast<uint32_t>(std::ranges::count(snapshot.accesses, pass, &Rg::AccessInfo::pass));
    }

    bool HasAccess(const Rg::RenderGraphSnapshot& snapshot, const std::string& pass, const std::string& resource,
                   Rg::AccessKind kind)
    {
        return std::ranges::any_of(snapshot.accesses, [&](const Rg::AccessInfo& access) {
            return access.pass == pass && access.resource == resource && access.kind == kind;
        });
    }

    // position のパスの前に計画したバリア。
    std::span<const Rg::PlannedBarrier> BarriersBefore(const Rg::CompiledGraph& compiled, uint32_t position)
    {
        const Rg::BarrierRange range = compiled.pass_barrier_ranges[position];
        return std::span<const Rg::PlannedBarrier>(compiled.barriers).subspan(range.first, range.count);
    }

    namespace Tests
    {
        // DeferredRenderer と同じ並び: GBuffer → SceneUpdate → GatherSamples（Graphics）→ SCGI の 4 つ（SurfaceCache
        // の取り込みと登録をそのまま呼ぶ）→ Resolve（Graphics）→ 出力。SceneUpdate、GatherSamples、Resolve は
        // デバイスを要るので、同じ名前、キュー、キャッシュへの宣言のパスで置き換える。
        SurfaceCacheGraphResources BuildSurfaceCacheGraph(Rg::RenderGraph& graph, bool with_environment_sh9 = false)
        {
            const Rg::BufferHandle acceleration_structures = graph.ImportAccelerationStructure("SCGI TLAS");
            SurfaceCacheGraphResources resources =
                SurfaceCache::ImportResources(graph, nullptr, acceleration_structures);
            if (with_environment_sh9)
            {
                resources.environment_sh9 =
                    graph.ImportBuffer("Environment SH9", {.initial_state = ResourceState::UnorderedAccess,
                                                           .final_state = ResourceState::UnorderedAccess});
            }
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
                "SurfaceCacheSceneUpdate",
                [&](RenderGraphBuilder& builder) {
                    builder.AllowPassCulling(false);
                    builder.Write(acceleration_structures, Rg::Access::AccelerationStructureWrite);
                },
                [](RenderGraphContext&) {});
            graph.AddPass(
                "SurfaceCacheGatherSamples",
                [&](RenderGraphBuilder& builder) {
                    builder.AllowPassCulling(false);
                    builder.Read(depth, Rg::Access::ComputeShaderRead);
                    builder.Write(resources.gpu_samples, Rg::Access::UnorderedAccess);
                },
                [](RenderGraphContext&) {});
            SurfaceCache::AddPasses(graph, nullptr, resources);
            graph.AddPass(
                "SurfaceCacheResolve",
                [&](RenderGraphBuilder& builder) {
                    builder.Read(resources.patches, Rg::Access::UnorderedAccess);
                    builder.Write(output);
                },
                [](RenderGraphContext&) {});
            return resources;
        }
    }
}

TEST_CASE("surface cache update passes run on the compute queue and resolve stays on graphics")
{
    Rg::RenderGraph graph;
    static_cast<void>(Tests::BuildSurfaceCacheGraph(graph));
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

TEST_CASE("SurfaceCache: 4 つの Compute のパスが、キャッシュのバッファの読み書きを宣言する")
{
    Rg::RenderGraph graph;
    static_cast<void>(Tests::BuildSurfaceCacheGraph(graph));
    static_cast<void>(graph.Compile());
    const Rg::RenderGraphSnapshot snapshot = graph.CaptureSnapshot();
    for (const char* name : UPDATE_PASSES)
    {
        const std::string pass_name = name;
        CAPTURE(pass_name);
        CHECK(CountAccesses(snapshot, name) > 0);
    }
    using Rg::AccessKind;
    // シェーダの RWStructuredBuffer は UAV の書き（スナップショットでは読み書き）、StructuredBuffer と
    // RaytracingAccelerationStructure は読み。
    CHECK(HasAccess(snapshot, "SurfaceCacheAllocate", "SCGI Patches", AccessKind::ReadWrite));
    CHECK(HasAccess(snapshot, "SurfaceCacheAllocate", "SCGI Geometry", AccessKind::ReadWrite));
    CHECK(HasAccess(snapshot, "SurfaceCacheAllocate", "SCGI Counters", AccessKind::ReadWrite));
    CHECK(HasAccess(snapshot, "SurfaceCacheAllocate", "SCGI Samples", AccessKind::Read));
    CHECK(HasAccess(snapshot, "SurfaceCacheSchedule", "SCGI Counters", AccessKind::ReadWrite));
    CHECK(HasAccess(snapshot, "SurfaceCacheSchedule", "SCGI Patches", AccessKind::ReadWrite));
    CHECK(HasAccess(snapshot, "SurfaceCacheSchedule", "SCGI Update List", AccessKind::ReadWrite));
    CHECK(HasAccess(snapshot, "SurfaceCacheTrace", "SCGI Patches", AccessKind::ReadWrite));
    CHECK(HasAccess(snapshot, "SurfaceCacheTrace", "SCGI Geometry", AccessKind::ReadWrite));
    CHECK(HasAccess(snapshot, "SurfaceCacheTrace", "SCGI Counters", AccessKind::ReadWrite));
    CHECK(HasAccess(snapshot, "SurfaceCacheTrace", "SCGI Update List", AccessKind::ReadWrite));
    CHECK(HasAccess(snapshot, "SurfaceCacheTrace", "SCGI TLAS", AccessKind::Read));
    CHECK(HasAccess(snapshot, "SurfaceCacheEvict", "SCGI Patches", AccessKind::ReadWrite));
}

TEST_CASE("SurfaceCache: 空の SH9 を渡すと、Trace が読みを宣言する")
{
    const auto touches_sh9 = [](const Rg::RenderGraphSnapshot& snapshot) {
        return std::ranges::any_of(snapshot.accesses,
                                   [](const Rg::AccessInfo& access) { return access.resource == "Environment SH9"; });
    };
    {
        Rg::RenderGraph graph;
        static_cast<void>(Tests::BuildSurfaceCacheGraph(graph, true));
        static_cast<void>(graph.Compile());
        CHECK(HasAccess(graph.CaptureSnapshot(), "SurfaceCacheTrace", "Environment SH9", Rg::AccessKind::Read));
    }
    {
        Rg::RenderGraph graph;
        static_cast<void>(Tests::BuildSurfaceCacheGraph(graph));
        static_cast<void>(graph.Compile());
        CHECK_FALSE(touches_sh9(graph.CaptureSnapshot()));
    }
}

TEST_CASE("SurfaceCache: 宣言から、Allocate と Trace の前の Graphics の待ちと、Resolve の前の Compute の待ちが決まる")
{
    Rg::RenderGraph graph;
    static_cast<void>(Tests::BuildSurfaceCacheGraph(graph));
    const Rg::CompiledGraph& compiled = graph.Compile();
    const uint32_t allocate = FindPosition(graph, compiled, "SurfaceCacheAllocate");
    const uint32_t trace = FindPosition(graph, compiled, "SurfaceCacheTrace");
    const uint32_t evict = FindPosition(graph, compiled, "SurfaceCacheEvict");
    const uint32_t resolve = FindPosition(graph, compiled, "SurfaceCacheResolve");

    // バリアは Graphics が出す。Allocate の前のサンプルの表の遷移と、Trace の前の TLAS のバリアは、それぞれの
    // パスの位置で出るので、Compute はその位置の Graphics を待つ（GatherSamples と SceneUpdate は、その前に済む）。
    // Schedule と Evict は Compute だけが触るバッファを使うので、待たない。Resolve は Evict が書いたパッチの表を読む。
    // フレームの終わりの遷移は、Resolve の前の待ちで足りる。
    REQUIRE(compiled.queue_syncs.size() == 3);
    CHECK(compiled.queue_syncs[0].signal_queue == QueueType::Graphics);
    CHECK(compiled.queue_syncs[0].wait_queue == QueueType::Compute);
    CHECK(compiled.queue_syncs[0].signal_position == allocate);
    CHECK(compiled.queue_syncs[0].wait_position == allocate);
    CHECK(compiled.queue_syncs[1].signal_queue == QueueType::Graphics);
    CHECK(compiled.queue_syncs[1].wait_queue == QueueType::Compute);
    CHECK(compiled.queue_syncs[1].signal_position == trace);
    CHECK(compiled.queue_syncs[1].wait_position == trace);
    CHECK(compiled.queue_syncs[2].signal_queue == QueueType::Compute);
    CHECK(compiled.queue_syncs[2].wait_queue == QueueType::Graphics);
    CHECK(compiled.queue_syncs[2].signal_position == evict);
    CHECK(compiled.queue_syncs[2].wait_position == resolve);
}

TEST_CASE("SurfaceCache: バリアの計画は、サンプルの表の遷移と TLAS のバリアだけ")
{
    // キャッシュの本体のバッファ（パッチの表、ジオメトリ、カウンタ、更新の一覧）は、取り込みの初めから終わりまで
    // UnorderedAccess のままで、遷移が無い（次のフレームの Allocate も遷移なしに使う）。
    Rg::RenderGraph graph;
    const SurfaceCacheGraphResources resources = Tests::BuildSurfaceCacheGraph(graph);
    const Rg::CompiledGraph& compiled = graph.Compile();
    for (const Rg::BufferHandle persistent :
         {resources.patches, resources.geometry, resources.counters, resources.update_list})
    {
        CAPTURE(persistent.index);
        CHECK(std::ranges::none_of(compiled.barriers, [&](const Rg::PlannedBarrier& barrier) {
            return barrier.resource.index == persistent.index;
        }));
    }

    // GatherSamples が UAV で書いたサンプルの表を、Allocate が Compute のキューで読む。
    const auto before_allocate = BarriersBefore(compiled, FindPosition(graph, compiled, "SurfaceCacheAllocate"));
    REQUIRE(before_allocate.size() == 1);
    CHECK(before_allocate[0].resource.index == resources.gpu_samples.index);
    CHECK(before_allocate[0].before == ResourceState::UnorderedAccess);
    CHECK(before_allocate[0].after == ResourceState::NonPixelShaderResource);
    // SceneUpdate が構築した TLAS を、Trace が読む前に、UAV のバリアを 1 つ。
    const auto before_trace = BarriersBefore(compiled, FindPosition(graph, compiled, "SurfaceCacheTrace"));
    REQUIRE(before_trace.size() == 1);
    CHECK(before_trace[0].resource.index == resources.acceleration_structures.index);
    CHECK(before_trace[0].IsUavBarrier());
    CHECK(BarriersBefore(compiled, FindPosition(graph, compiled, "SurfaceCacheSchedule")).empty());
    CHECK(BarriersBefore(compiled, FindPosition(graph, compiled, "SurfaceCacheEvict")).empty());
    // フレームの終わりに、サンプルの表を次のフレームの GatherSamples が書ける状態へ戻す。取り込んだバッファの
    // 終わりの遷移は、これだけ。
    const auto final_barriers = std::span<const Rg::PlannedBarrier>(compiled.barriers)
                                    .subspan(compiled.final_barrier_range.first, compiled.final_barrier_range.count);
    const auto is_sample_restore = [&](const Rg::PlannedBarrier& barrier) {
        return barrier.resource.index == resources.gpu_samples.index &&
               barrier.before == ResourceState::NonPixelShaderResource &&
               barrier.after == ResourceState::UnorderedAccess;
    };
    CHECK(std::ranges::count_if(final_barriers, is_sample_restore) == 1);
    CHECK(std::ranges::none_of(final_barriers, [&](const Rg::PlannedBarrier& barrier) {
        return barrier.resource.index == resources.acceleration_structures.index;
    }));
}
