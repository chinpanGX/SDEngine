#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestFiles.h"
#include "RenderGraph/QueueType.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/RenderGraphSnapshot.h"
#include "RenderGraph/RenderGraphSnapshotJson.h"

namespace
{
    namespace Rg = SDEngine::RenderGraph;
    using Rg::RenderGraphBuilder;
    using Rg::RenderGraphContext;
    using Rg::TextureHandle;
    using SDEngine::RenderHardwareInterface::Format;

    constexpr Rg::TextureDesc SMALL = {.width = 8, .height = 8, .format = Format::Rgba8Unorm};
    constexpr Rg::ImportedTextureDesc OUTPUT_DESC = {.width = 8, .height = 8, .format = Format::Rgba8Unorm};

    // GBuffer → Lighting → Output と、出力を使わない Unused（FR-RG-03 のカリングのテストと同じ形）。
    // GBuffer は GBufferAlbedo を作って書き、Lighting は GBufferAlbedo を読んで LightingResult を作って書く。
    // Output は LightingResult を UnorderedAccess で読み書き（R と W の両方なので RW）し、取り込んだ Output
    // に書く（根）。
    void BuildThreePassGraphWithUnusedPass(Rg::RenderGraph& graph, bool with_post = false)
    {
        TextureHandle albedo;
        TextureHandle lighting;
        graph.AddPass(
            "GBuffer",
            [&](RenderGraphBuilder& builder) {
                albedo = builder.Create("GBufferAlbedo", SMALL);
                builder.Write(albedo);
            },
            [](RenderGraphContext&) {});
        graph.AddPass(
            "Lighting",
            [&](RenderGraphBuilder& builder) {
                builder.Read(albedo);
                lighting = builder.Create("LightingResult", SMALL);
                builder.Write(lighting);
            },
            [](RenderGraphContext&) {});
        const TextureHandle output = graph.ImportTexture("Output", OUTPUT_DESC);
        graph.AddPass(
            "Output",
            [&](RenderGraphBuilder& builder) {
                builder.Read(lighting, Rg::Access::UnorderedAccess);
                builder.Write(lighting, Rg::Access::UnorderedAccess);
                builder.Write(output);
            },
            [](RenderGraphContext&) {});
        graph.AddPass(
            "Unused",
            [&](RenderGraphBuilder& builder) {
                const TextureHandle unused = builder.Create("UnusedResult", SMALL);
                builder.Write(unused);
            },
            [](RenderGraphContext&) {});
        if (with_post)
        {
            graph.AddPass(
                "Post", [&](RenderGraphBuilder& builder) { builder.Write(output); }, [](RenderGraphContext&) {});
        }
    }

    std::vector<std::string> PassNames(const Rg::RenderGraphSnapshot& snapshot)
    {
        std::vector<std::string> names;
        for (const Rg::PassInfo& pass : snapshot.passes)
        {
            names.push_back(pass.name);
        }
        return names;
    }

    const Rg::PassInfo& FindPass(const Rg::RenderGraphSnapshot& snapshot, const std::string& name)
    {
        const auto found = std::ranges::find(snapshot.passes, name, &Rg::PassInfo::name);
        REQUIRE(found != snapshot.passes.end());
        return *found;
    }

    const Rg::ResourceInfo& FindResource(const Rg::RenderGraphSnapshot& snapshot, const std::string& name)
    {
        const auto found = std::ranges::find(snapshot.resources, name, &Rg::ResourceInfo::name);
        REQUIRE(found != snapshot.resources.end());
        return *found;
    }

    Rg::AccessKind FindAccess(const Rg::RenderGraphSnapshot& snapshot, const std::string& pass,
                              const std::string& resource)
    {
        const auto found = std::ranges::find_if(snapshot.accesses, [&](const Rg::AccessInfo& access) {
            return access.pass == pass && access.resource == resource;
        });
        REQUIRE(found != snapshot.accesses.end());
        return found->kind;
    }
}

// 受け入れ条件 1（FR-RG-06）
TEST_CASE("the snapshot lists passes, resources, accesses, lifetimes, culling and queues")
{
    Rg::RenderGraph graph; // デバイスを使わない（FR-RG-01）
    BuildThreePassGraphWithUnusedPass(graph);
    graph.Compile();

    const auto snapshot = graph.CaptureSnapshot();
    REQUIRE(snapshot.passes.size() == 4);
    CHECK(PassNames(snapshot) == std::vector<std::string>{"GBuffer", "Lighting", "Output", "Unused"});
    CHECK(FindPass(snapshot, "Unused").culled);
    CHECK_FALSE(FindPass(snapshot, "Output").culled);
    CHECK(FindPass(snapshot, "Lighting").queue == Rg::QueueType::Graphics);
    CHECK(FindPass(snapshot, "GBuffer").order == 0);
    CHECK(FindPass(snapshot, "Output").order == 2);
    CHECK(FindPass(snapshot, "Unused").order == -1);

    REQUIRE(snapshot.resources.size() == 4);
    const auto& albedo = FindResource(snapshot, "GBufferAlbedo");
    CHECK(albedo.first_pass == "GBuffer");
    CHECK(albedo.last_pass == "Lighting");
    const auto& lighting = FindResource(snapshot, "LightingResult");
    CHECK(lighting.first_pass == "Lighting");
    CHECK(lighting.last_pass == "Output");
    // カリングされたパスだけが使うリソースは、生存区間が無い。
    CHECK(FindResource(snapshot, "UnusedResult").first_pass.empty());

    CHECK(FindAccess(snapshot, "Lighting", "GBufferAlbedo") == Rg::AccessKind::Read);
    CHECK(FindAccess(snapshot, "GBuffer", "GBufferAlbedo") == Rg::AccessKind::Write);
    CHECK(FindAccess(snapshot, "Output", "LightingResult") == Rg::AccessKind::ReadWrite);
    CHECK(FindAccess(snapshot, "Output", "Output") == Rg::AccessKind::Write);
}

TEST_CASE("a write with UnorderedAccess is read-write even when the pass declares no read")
{
    Rg::RenderGraph graph;
    TextureHandle target;
    graph.AddPass(
        "Fill",
        [&](RenderGraphBuilder& builder) {
            target = builder.Create("Target", SMALL);
            builder.Write(target, Rg::Access::UnorderedAccess);
        },
        [](RenderGraphContext&) {});
    graph.AddPass("Use", [&](RenderGraphBuilder& builder) { builder.Read(target); }, [](RenderGraphContext&) {});
    graph.Compile();
    CHECK(FindAccess(graph.CaptureSnapshot(), "Fill", "Target") == Rg::AccessKind::ReadWrite);
}

TEST_CASE("the snapshot JSON has the graph keys and the barrier keys, and the graph part equals the shared test data")
{
    Rg::RenderGraph graph;
    BuildThreePassGraphWithUnusedPass(graph);
    graph.Compile();

    nlohmann::json json = Rg::ToJson(graph.CaptureSnapshot());
    REQUIRE(json.is_object());
    std::vector<std::string> keys;
    for (const auto& [key, value] : json.items())
    {
        keys.push_back(key);
    }
    std::ranges::sort(keys);
    CHECK(keys == std::vector<std::string>{"accesses", "barrierCount", "barrierMode", "passes", "resources"});
    // 方式と本数（FR-RG-07）は BarrierCountTests が確かめる。共有のデータ（C# のデバッガが読む）には入れない。
    json.erase("barrierMode");
    json.erase("barrierCount");

    // C# の ViewModel テストと同じファイル（D-TST-09）。
    const auto path = SDEngine::Tests::FindRepositoryRoot() / "Tests/Data/Debugger/render_graph_snapshot.json";
    CHECK(json == nlohmann::json::parse(SDEngine::Tests::ReadAllBytes(path)));
}

TEST_CASE("the structure hash changes only when the graph structure changes")
{
    Rg::RenderGraph first;
    BuildThreePassGraphWithUnusedPass(first);
    Rg::RenderGraph second;
    BuildThreePassGraphWithUnusedPass(second);
    CHECK(first.GetStructureHash() == second.GetStructureHash());

    Rg::RenderGraph with_post;
    BuildThreePassGraphWithUnusedPass(with_post, /*with_post=*/true);
    CHECK(with_post.GetStructureHash() != first.GetStructureHash());

    // 使い回し（Reset）のあとに同じグラフを組み直しても、同じ値。
    first.Reset();
    BuildThreePassGraphWithUnusedPass(first);
    CHECK(first.GetStructureHash() == second.GetStructureHash());
}
