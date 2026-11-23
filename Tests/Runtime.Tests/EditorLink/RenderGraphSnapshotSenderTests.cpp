#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "EditorLink/Protocol/Messages.h"
#include "EditorLink/RenderGraphSnapshotSender.h"
#include "RenderGraph/RenderGraph.h"

namespace
{
    namespace Rg = SDEngine::RenderGraph;
    namespace El = SDEngine::EditorLink;
    using Rg::RenderGraphBuilder;
    using Rg::RenderGraphContext;
    using Rg::TextureHandle;

    constexpr Rg::ImportedTextureDesc OUTPUT_DESC = {.width = 8, .height = 8};

    // Clear → Scene が取り込んだ BackBuffer に書く。with_post のときは Post も足す。
    void Build(Rg::RenderGraph& graph, bool with_post)
    {
        graph.Reset();
        const TextureHandle back_buffer = graph.ImportTexture("BackBuffer", OUTPUT_DESC);
        graph.AddPass(
            "Clear", [&](RenderGraphBuilder& builder) { builder.Write(back_buffer); }, [](RenderGraphContext&) {});
        graph.AddPass(
            "Scene", [&](RenderGraphBuilder& builder) { builder.Write(back_buffer); }, [](RenderGraphContext&) {});
        if (with_post)
        {
            graph.AddPass(
                "Post", [&](RenderGraphBuilder& builder) { builder.Write(back_buffer); }, [](RenderGraphContext&) {});
        }
        graph.Compile();
    }

    El::Envelope SetLive(bool live)
    {
        El::SetRenderGraphLive message;
        message.live = live;
        return El::MakeEnvelope(message);
    }

    struct Harness
    {
        std::vector<El::Envelope> sent;
        El::RenderGraphSnapshotSender sender{[this](const El::Envelope& envelope) { this->sent.push_back(envelope); }};
        Rg::RenderGraph graph;
    };
}

// FR-RG-06: 構成が変わったときだけ送る（Q-DBG-02）。
TEST_CASE("the first frame sends the snapshot, the same structure does not send again, a changed one does")
{
    Harness harness;
    Build(harness.graph, false);
    CHECK(harness.sender.Update(harness.graph));
    REQUIRE(harness.sent.size() == 1);
    CHECK(harness.sent[0].kind == El::MessageKind::Event);
    CHECK(harness.sent[0].type == "RenderGraphSnapshot");
    const auto message = El::ReadMessage<El::RenderGraphSnapshot>(harness.sent[0]);
    REQUIRE(message.has_value());
    CHECK(message->passes.size() == 2);
    CHECK(message->passes[0]["name"] == "Clear");
    CHECK(message->resources.size() == 1);
    CHECK(message->accesses.size() == 2);

    Build(harness.graph, false);
    CHECK_FALSE(harness.sender.Update(harness.graph));
    CHECK(harness.sent.size() == 1);

    Build(harness.graph, true);
    CHECK(harness.sender.Update(harness.graph));
    CHECK(harness.sent.size() == 2);
}

TEST_CASE("while paused, changes are not sent; pausing and going live again send one snapshot each")
{
    Harness harness;
    Build(harness.graph, false);
    REQUIRE(harness.sender.Update(harness.graph));
    harness.sent.clear();

    CHECK(harness.sender.HandleMessage(SetLive(false)));
    CHECK_FALSE(harness.sender.IsLive());
    // Paused にしたときに 1 回送る。
    CHECK(harness.sender.Update(harness.graph));
    CHECK(harness.sent.size() == 1);

    // 止めているあいだは、構成が変わっても送らない。
    Build(harness.graph, true);
    CHECK_FALSE(harness.sender.Update(harness.graph));
    CHECK(harness.sent.size() == 1);

    // Live に戻したときに、今の情報を 1 回送る。
    CHECK(harness.sender.HandleMessage(SetLive(true)));
    CHECK(harness.sender.Update(harness.graph));
    REQUIRE(harness.sent.size() == 2);
    const auto message = El::ReadMessage<El::RenderGraphSnapshot>(harness.sent[1]);
    REQUIRE(message.has_value());
    CHECK(message->passes.size() == 3);
    CHECK_FALSE(harness.sender.Update(harness.graph));
}

TEST_CASE("messages other than SetRenderGraphLive are not handled")
{
    Harness harness;
    CHECK_FALSE(harness.sender.HandleMessage(El::MakeEnvelope(El::Bye{})));
}

TEST_CASE("the log line lists the pass names in registration order")
{
    Rg::RenderGraph graph;
    Build(graph, true);
    CHECK(El::RenderGraphSnapshotSender::FormatLogLine(graph.CaptureSnapshot()) ==
          "Render Graph のスナップショットを送った: パス=Clear,Scene,Post");
}
