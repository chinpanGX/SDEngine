#include <cstdint>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/RenderGraphSnapshot.h"
#include "RenderGraph/RenderGraphSnapshotJson.h"
#include "RenderHardwareInterface/BarrierMode.h"

namespace
{
    namespace Rg = SDEngine::RenderGraph;
    using Rg::RenderGraphBuilder;
    using Rg::RenderGraphContext;
    using Rg::TextureHandle;
    using SDEngine::RenderHardwareInterface::BarrierMode;
    using SDEngine::RenderHardwareInterface::Format;

    constexpr Rg::TextureDesc SMALL = {.width = 8, .height = 8, .format = Format::Rgba8Unorm};
    constexpr Rg::ImportedTextureDesc OUTPUT_DESC = {.width = 8, .height = 8, .format = Format::Rgba8Unorm};

    namespace Tests
    {
        // GBuffer → Lighting → Post → 出力。Lighting は GBuffer を、Post は Lighting の結果を読む（Deferred の形）。
        void BuildDeferredShapedGraph(Rg::RenderGraph& graph)
        {
            TextureHandle albedo;
            TextureHandle lighting;
            TextureHandle post;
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
            graph.AddPass(
                "Post",
                [&](RenderGraphBuilder& builder) {
                    builder.Read(lighting);
                    post = builder.Create("PostResult", SMALL);
                    builder.Write(post, Rg::Access::UnorderedAccess);
                },
                [](RenderGraphContext&) {});
            const TextureHandle output = graph.ImportTexture("Output", OUTPUT_DESC);
            graph.AddPass(
                "Output",
                [&](RenderGraphBuilder& builder) {
                    builder.Read(post);
                    builder.Write(output);
                },
                [](RenderGraphContext&) {});
        }
    }
}

TEST_CASE("enhanced barriers never emit more barriers than legacy barriers for the deferred shaped graph")
{
    Rg::RenderGraph legacy_graph;
    Rg::RenderGraph enhanced_graph;
    Tests::BuildDeferredShapedGraph(legacy_graph);
    Tests::BuildDeferredShapedGraph(enhanced_graph);
    legacy_graph.SetBarrierMode(BarrierMode::Legacy);
    enhanced_graph.SetBarrierMode(BarrierMode::Enhanced);
    const Rg::CompiledGraph& legacy = legacy_graph.Compile();
    const Rg::CompiledGraph& enhanced = enhanced_graph.Compile();
    CHECK(enhanced.emitted_barrier_count <= legacy.emitted_barrier_count);
    CHECK(legacy.emitted_barrier_count > 0);
    CHECK(legacy.barrier_mode == BarrierMode::Legacy);
    CHECK(enhanced.barrier_mode == BarrierMode::Enhanced);
}

TEST_CASE("render graph snapshot json keeps the barrier mode and count")
{
    Rg::RenderGraph graph;
    Tests::BuildDeferredShapedGraph(graph);
    graph.SetBarrierMode(BarrierMode::Enhanced);
    const Rg::CompiledGraph& compiled = graph.Compile();
    const nlohmann::json json = Rg::ToJson(graph.CaptureSnapshot());
    CHECK(json.at("barrierMode").get<std::string>() == "enhanced");
    CHECK(json.at("barrierCount").get<uint32_t>() == compiled.emitted_barrier_count);

    Rg::RenderGraph legacy_graph;
    Tests::BuildDeferredShapedGraph(legacy_graph);
    legacy_graph.Compile();
    const nlohmann::json legacy_json = Rg::ToJson(legacy_graph.CaptureSnapshot());
    CHECK(legacy_json.at("barrierMode").get<std::string>() == "legacy");
}
