#include <cstdint>
#include <string>

#include <doctest/doctest.h>

#include "Common/ChildProcess.h"
#include "RenderGraph/RenderGraph.h"

namespace
{
    namespace Rg = SDEngine::RenderGraph;
    using Rg::RenderGraphBuilder;
    using Rg::RenderGraphContext;
    using Rg::TextureHandle;
    using SDEngine::RenderHardwareInterface::Format;

    constexpr Rg::TextureDesc SMALL = {.width = 8, .height = 8, .format = Format::Rgba8Unorm};

    bool HasDependency(const Rg::CompiledGraph& compiled, uint32_t pass, uint32_t depends_on)
    {
        for (const Rg::PassDependency& dependency : compiled.dependencies)
        {
            if (dependency.pass == pass && dependency.depends_on == depends_on)
            {
                return true;
            }
        }
        return false;
    }
}

TEST_CASE("the dependency of each pass points to the last pass that wrote the resource it reads")
{
    Rg::RenderGraph graph;
    TextureHandle x;
    TextureHandle y;
    graph.AddPass(
        "A",
        [&](RenderGraphBuilder& builder) {
            x = builder.Create("X", SMALL);
            builder.Write(x);
        },
        [](RenderGraphContext&) {});
    graph.AddPass(
        "B",
        [&](RenderGraphBuilder& builder) {
            builder.Read(x);
            y = builder.Create("Y", SMALL);
            builder.Write(y);
        },
        [](RenderGraphContext&) {});
    graph.AddPass(
        "C",
        [&](RenderGraphBuilder& builder) {
            builder.Read(y);
            builder.AllowPassCulling(false);
        },
        [](RenderGraphContext&) {});

    const Rg::CompiledGraph& compiled = graph.Compile();
    REQUIRE(compiled.pass_order.size() == 3);
    CHECK(compiled.pass_order[0] == 0);
    CHECK(compiled.pass_order[1] == 1);
    CHECK(compiled.pass_order[2] == 2);
    CHECK(compiled.dependencies.size() == 2);
    CHECK(HasDependency(compiled, 1, 0));
    CHECK(HasDependency(compiled, 2, 1));
}

TEST_CASE("a pass that reads two resources written by the same pass has one dependency on it")
{
    Rg::RenderGraph graph;
    TextureHandle x;
    TextureHandle y;
    graph.AddPass(
        "A",
        [&](RenderGraphBuilder& builder) {
            x = builder.Create("X", SMALL);
            y = builder.Create("Y", SMALL);
            builder.Write(x);
            builder.Write(y);
        },
        [](RenderGraphContext&) {});
    graph.AddPass(
        "B",
        [&](RenderGraphBuilder& builder) {
            builder.Read(x);
            builder.Read(y);
            builder.AllowPassCulling(false);
        },
        [](RenderGraphContext&) {});

    const Rg::CompiledGraph& compiled = graph.Compile();
    CHECK(compiled.dependencies.size() == 1);
    CHECK(HasDependency(compiled, 1, 0));
}

TEST_CASE("independent passes keep the registration order")
{
    Rg::RenderGraph graph;
    for (const char* name : {"A", "B", "C"})
    {
        graph.AddPass(
            name,
            [&](RenderGraphBuilder& builder) {
                const TextureHandle texture = builder.Create(name, SMALL);
                builder.Write(texture);
                builder.AllowPassCulling(false);
            },
            [](RenderGraphContext&) {});
    }

    const Rg::CompiledGraph& compiled = graph.Compile();
    REQUIRE(compiled.pass_order.size() == 3);
    CHECK(compiled.pass_order[0] == 0);
    CHECK(compiled.pass_order[1] == 1);
    CHECK(compiled.pass_order[2] == 2);
    CHECK(compiled.dependencies.empty());
}

TEST_CASE("an imported texture can be read by the first pass")
{
    Rg::RenderGraph graph;
    const TextureHandle imported = graph.ImportTexture("T", {.width = 8, .height = 8, .format = Format::Rgba8Unorm});
    graph.AddPass(
        "First",
        [&](RenderGraphBuilder& builder) {
            builder.Read(imported);
            builder.AllowPassCulling(false);
        },
        [](RenderGraphContext&) {});

    const Rg::CompiledGraph& compiled = graph.Compile();
    CHECK(compiled.pass_order.size() == 1);
    CHECK(compiled.dependencies.empty());
}

TEST_CASE("Read and Write use ShaderRead and RenderTarget by default")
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
        "B",
        [&](RenderGraphBuilder& builder) {
            builder.Read(x);
            builder.Write(x, Rg::Access::UnorderedAccess);
        },
        [](RenderGraphContext&) {});

    CHECK(graph.GetPass(0).writes.front().access == Rg::Access::RenderTarget);
    CHECK(graph.GetPass(1).reads.front().access == Rg::Access::ShaderRead);
    CHECK(graph.GetPass(1).writes.front().access == Rg::Access::UnorderedAccess);
}

// まだ誰も書いていないリソースを読む宣言は Check で止まる。止まる処理は子プロセスで確かめる。
TEST_CASE("child: reading a resource nobody wrote stops" * doctest::skip())
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    Rg::RenderGraph graph;
    TextureHandle x;
    graph.AddPass(
        "A", [&](RenderGraphBuilder& builder) { x = builder.Create("X", SMALL); }, [](RenderGraphContext&) {});
    graph.AddPass("B", [&](RenderGraphBuilder& builder) { builder.Read(x); }, [](RenderGraphContext&) {});
    (void)graph.Compile();
}

TEST_CASE("reading a resource that no pass wrote stops the program")
{
    const SDEngine::Tests::ChildProcessResult result =
        SDEngine::Tests::RunTestCaseInChildProcess("child: reading a resource nobody wrote stops");

    INFO(result.output);
    CHECK(result.exit_code == 3);
    CHECK(result.output.find("まだどのパスも書いていないリソースを読む宣言") != std::string::npos);
}
