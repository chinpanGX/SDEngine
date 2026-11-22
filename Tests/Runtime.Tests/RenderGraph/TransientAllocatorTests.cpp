#include <cstdint>
#include <ranges>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/TransientAllocator.h"

namespace
{
    namespace Rg = SDEngine::RenderGraph;
    using Rg::Detail::TransientLayout;
    using Rg::Detail::TransientRequest;
    using SDEngine::RenderHardwareInterface::Format;

    constexpr uint64_t KIBI = 1024;

    bool LifetimesOverlap(const TransientRequest& a, const TransientRequest& b)
    {
        return a.lifetime.first <= b.lifetime.last && b.lifetime.first <= a.lifetime.last;
    }

    bool RangesOverlap(uint64_t offset_a, uint64_t size_a, uint64_t offset_b, uint64_t size_b)
    {
        return offset_a < offset_b + size_b && offset_b < offset_a + size_a;
    }

    // 寿命が重なる 2 つのリソースは、メモリの範囲が重ならない（すべての組で確かめる）
    void CheckConsistent(std::span<const TransientRequest> requests, const TransientLayout& layout)
    {
        REQUIRE(layout.offsets.size() == requests.size());
        for (const auto& [i, a] : std::views::enumerate(requests))
        {
            for (const auto& [j, b] : std::views::enumerate(requests))
            {
                if (i >= j || !LifetimesOverlap(a, b))
                {
                    continue;
                }
                CHECK_FALSE(RangesOverlap(layout.offsets[i], a.size, layout.offsets[j], b.size));
            }
            CHECK(layout.offsets[i] % a.alignment == 0);
            CHECK(layout.offsets[i] + a.size <= layout.heap_size);
        }
    }

    constexpr Rg::TextureDesc SMALL = {.width = 8, .height = 8, .format = Format::Rgba8Unorm};
    constexpr Rg::ImportedTextureDesc OUTPUT_DESC = {.width = 8, .height = 8, .format = Format::Rgba8Unorm};
}

TEST_CASE("resources whose lifetimes overlap never share memory")
{
    const std::vector<TransientRequest> requests = {
        {.size = 256 * KIBI, .alignment = 64 * KIBI, .lifetime = {.first = 0, .last = 1}},
        {.size = 64 * KIBI, .alignment = 64 * KIBI, .lifetime = {.first = 1, .last = 2}},
        {.size = 128 * KIBI, .alignment = 64 * KIBI, .lifetime = {.first = 1, .last = 4}},
        {.size = 256 * KIBI, .alignment = 64 * KIBI, .lifetime = {.first = 2, .last = 3}},
        {.size = 16 * KIBI, .alignment = 4 * KIBI, .lifetime = {.first = 0, .last = 5}},
        {.size = 192 * KIBI, .alignment = 64 * KIBI, .lifetime = {.first = 4, .last = 6}},
        {.size = 64 * KIBI, .alignment = 64 * KIBI, .lifetime = {.first = 5, .last = 5}},
        {.size = 512 * KIBI, .alignment = 64 * KIBI, .lifetime = {.first = 3, .last = 3}},
    };
    const TransientLayout layout = Rg::Detail::AssignTransientMemory(requests);
    CheckConsistent(requests, layout);
    CHECK(layout.heap_alignment == 64 * KIBI);
    CHECK(layout.heap_size % layout.heap_alignment == 0);
}

TEST_CASE("resources whose lifetimes do not overlap share memory")
{
    const std::vector<TransientRequest> requests = {
        {.size = 256 * KIBI, .alignment = 64 * KIBI, .lifetime = {.first = 0, .last = 1}},
        {.size = 256 * KIBI, .alignment = 64 * KIBI, .lifetime = {.first = 2, .last = 3}},
    };
    const TransientLayout layout = Rg::Detail::AssignTransientMemory(requests);
    CheckConsistent(requests, layout);
    CHECK(layout.offsets[0] == layout.offsets[1]);
    CHECK(layout.heap_size == 256 * KIBI);
}

TEST_CASE("a resource that ends where another begins does not share memory with it")
{
    const std::vector<TransientRequest> requests = {
        {.size = 64 * KIBI, .alignment = 64 * KIBI, .lifetime = {.first = 0, .last = 1}},
        {.size = 64 * KIBI, .alignment = 64 * KIBI, .lifetime = {.first = 1, .last = 2}},
    };
    const TransientLayout layout = Rg::Detail::AssignTransientMemory(requests);
    CheckConsistent(requests, layout);
    CHECK(layout.heap_size == 128 * KIBI);
}

TEST_CASE("an empty request list gives an empty heap")
{
    const TransientLayout layout = Rg::Detail::AssignTransientMemory({});
    CHECK(layout.offsets.empty());
    CHECK(layout.heap_size == 0);
}

TEST_CASE("lifetimes are computed from the execution list, ignoring culled passes")
{
    Rg::RenderGraph graph;
    Rg::TextureHandle a;
    Rg::TextureHandle b;
    Rg::TextureHandle culled_only;
    Rg::TextureHandle written_by_later;
    graph.AddPass(
        "WriteA",
        [&](Rg::RenderGraphBuilder& builder) {
            a = builder.Create("A", SMALL);
            builder.Write(a);
        },
        [](Rg::RenderGraphContext&) {});
    // 出力を使わないので、カリングされる。A を読むが、A の寿命には数えない。
    graph.AddPass(
        "CulledReadsA",
        [&](Rg::RenderGraphBuilder& builder) {
            builder.Read(a);
            culled_only = builder.Create("CulledOnly", SMALL);
            builder.Write(culled_only);
        },
        [](Rg::RenderGraphContext&) {});
    graph.AddPass(
        "AToB",
        [&](Rg::RenderGraphBuilder& builder) {
            builder.Read(a);
            b = builder.Create("B", SMALL);
            builder.Write(b);
        },
        [](Rg::RenderGraphContext&) {});
    graph.AddPass(
        "Unrelated",
        [&](Rg::RenderGraphBuilder& builder) {
            written_by_later = builder.Create("Later", SMALL);
            builder.Write(written_by_later);
        },
        [](Rg::RenderGraphContext&) {});
    const Rg::TextureHandle output = graph.ImportTexture("Output", OUTPUT_DESC);
    graph.AddPass(
        "BToOutput",
        [&](Rg::RenderGraphBuilder& builder) {
            builder.Read(b);
            builder.Write(output);
        },
        [](Rg::RenderGraphContext&) {});

    const Rg::CompiledGraph& compiled = graph.Compile();
    // 実行するのは WriteA(0)、AToB(2)、BToOutput(4)。位置は、実行の一覧の中の 0、1、2。
    REQUIRE(compiled.GetExecutionList().size() == 3);
    REQUIRE(compiled.transient_lifetimes.size() == compiled.transient_descs.size());
    const auto lifetime_of = [&](Rg::TextureHandle handle) {
        const uint32_t transient = compiled.transient_index_of_resource[handle.index];
        REQUIRE(transient != Rg::CompiledGraph::NO_TRANSIENT);
        return compiled.transient_lifetimes[transient];
    };
    CHECK(lifetime_of(a) == Rg::TransientLifetime{.first = 0, .last = 1});
    CHECK(lifetime_of(b) == Rg::TransientLifetime{.first = 1, .last = 2});
    CHECK(compiled.transient_index_of_resource[culled_only.index] == Rg::CompiledGraph::NO_TRANSIENT);
    CHECK(compiled.transient_index_of_resource[written_by_later.index] == Rg::CompiledGraph::NO_TRANSIENT);
}
