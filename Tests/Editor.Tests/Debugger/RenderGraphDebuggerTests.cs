using SDEngine.Editor.Core.Debugger;
using SDEngine.Editor.Core.Protocol;
using Xunit;

namespace SDEngine.Editor.Tests.Debugger;

// Render Graph Viewer と Render Graph 情報のデバッガ連携: 「Render Graph」パネルの定義（C++ の RenderGraphPanelTests と共有の render_graph_panel.json）から Render Graph Viewer が作られ、
// ランタイムの RenderGraphSnapshot イベントが届き、Live / Paused の切り替えが SetRenderGraphLive で返る。
public sealed class RenderGraphDebuggerTests
{
    private static DebuggerFixture CreateWithRenderGraphPanel(bool receiveSnapshotFirst = false)
    {
        var fixture = DebuggerFixture.Create();
        if (receiveSnapshotFirst)
        {
            fixture.ReceiveRenderGraphSnapshot(TestData.Read(RenderGraphViewerFixture.SharedSnapshotPath));
        }
        fixture.ReceiveDefinitions(DebuggerFixture.ReadTestData("render_graph_panel.json"));
        return fixture;
    }

    private static RenderGraphViewerViewModel ViewerOf(DebuggerFixture fixture)
    {
        return Assert.IsType<RenderGraphViewerViewModel>(
            Assert.Single(fixture.Debugger.Panels.Single(panel => panel.Name == "Render Graph").Widgets.OfType<RenderGraphViewerViewModel>()));
    }

    [Fact]
    public void The_render_graph_matrix_widget_becomes_a_viewer()
    {
        var fixture = CreateWithRenderGraphPanel();
        var viewer = ViewerOf(fixture);
        Assert.Empty(viewer.Passes);
        Assert.True(viewer.IsLive);
    }

    [Fact]
    public void A_snapshot_event_is_applied_to_the_viewer()
    {
        var fixture = CreateWithRenderGraphPanel();
        fixture.ReceiveRenderGraphSnapshot(TestData.Read(RenderGraphViewerFixture.SharedSnapshotPath));
        var expected = RenderGraphFixture.ExpectedFrom(RenderGraphViewerFixture.SharedSnapshotPath);
        Assert.Equal(expected.PassNames, ViewerOf(fixture).Passes.Select(pass => pass.Name));
    }

    [Fact]
    public void A_snapshot_that_arrived_before_the_definitions_is_applied_when_the_viewer_is_created()
    {
        var fixture = CreateWithRenderGraphPanel(receiveSnapshotFirst: true);
        Assert.Equal(4, ViewerOf(fixture).Passes.Count);
    }

    [Fact]
    public void A_malformed_snapshot_event_is_ignored()
    {
        var fixture = CreateWithRenderGraphPanel();
        fixture.ReceiveRenderGraphSnapshot(TestData.Read(RenderGraphViewerFixture.SharedSnapshotPath));
        fixture.Channel.RaiseMessage(Envelope.Create(
            EnvelopeKind.Event,
            RenderGraphSnapshot.MessageType,
            new RenderGraphSnapshot { Passes = System.Text.Json.Nodes.JsonValue.Create(3) }));
        Assert.Equal(4, ViewerOf(fixture).Passes.Count);
    }

    [Fact]
    public void Switching_live_and_paused_sends_SetRenderGraphLive()
    {
        var fixture = CreateWithRenderGraphPanel();
        var viewer = ViewerOf(fixture);
        viewer.IsLive = false;
        Assert.False(fixture.Channel.LastSent<SetRenderGraphLive>().Live);
        viewer.IsLive = true;
        Assert.True(fixture.Channel.LastSent<SetRenderGraphLive>().Live);
        Assert.Equal(2, fixture.Channel.Sent<SetRenderGraphLive>().Count);
        Assert.Equal(EnvelopeKind.Command, fixture.Channel.SentEnvelopes.Last(envelope => envelope.Type == SetRenderGraphLive.MessageType).Kind);
    }

    [Fact]
    public void A_paused_viewer_does_not_take_snapshots_until_it_is_live_again()
    {
        var fixture = CreateWithRenderGraphPanel();
        var viewer = ViewerOf(fixture);
        fixture.ReceiveRenderGraphSnapshot(TestData.Read(RenderGraphViewerFixture.SharedSnapshotPath));
        viewer.IsLive = false;
        fixture.ReceiveRenderGraphSnapshot(TestData.Read(RenderGraphViewerFixture.SharedSnapshotPath).Replace("\"Unused\"", "\"Other\""));
        Assert.Contains("Unused", viewer.Passes.Select(pass => pass.Name));
        viewer.IsLive = true;
        Assert.Contains("Other", viewer.Passes.Select(pass => pass.Name));
    }

    [Fact]
    public void Rebuilding_the_panels_keeps_paused_and_the_view_settings_and_tells_the_runtime_again()
    {
        var fixture = CreateWithRenderGraphPanel();
        fixture.ReceiveRenderGraphSnapshot(TestData.Read(RenderGraphViewerFixture.SharedSnapshotPath));
        var viewer = ViewerOf(fixture);
        viewer.ShowCulled = false;
        viewer.PassFilter = "light";
        viewer.IsLive = false;
        var sentBefore = fixture.Channel.Sent<SetRenderGraphLive>().Count;

        // 定義が変わって、パネルが作り直される。
        fixture.ReceiveDefinitions(DebuggerFixture.ReadTestData("render_graph_panel.json"), revision: 2);

        var rebuilt = ViewerOf(fixture);
        Assert.NotSame(viewer, rebuilt);
        Assert.False(rebuilt.IsLive);
        Assert.False(rebuilt.ShowCulled);
        Assert.Equal("light", rebuilt.PassFilter);
        Assert.Equal(["Lighting"], rebuilt.Passes.Select(pass => pass.Name));
        Assert.False(fixture.Channel.LastSent<SetRenderGraphLive>().Live);
        Assert.Equal(sentBefore + 1, fixture.Channel.Sent<SetRenderGraphLive>().Count);
    }
}
