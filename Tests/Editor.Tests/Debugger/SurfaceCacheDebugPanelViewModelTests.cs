using SDEngine.Editor.Core.Debugger;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Selection;
using Xunit;

namespace SDEngine.Editor.Tests.Debugger;

/// <summary>「GI」パネルの定義（ランタイムのテストと同じデータ）から、Hash Occupancy の線グラフと、Scene View のクリックで選ぶ画素が働くこと（FR-DBG-11）。</summary>
public sealed class SurfaceCacheDebugPanelViewModelTests
{
    private static DebuggerFixture CreateFixture() =>
        DebuggerFixture.CreateWithDefinitions(DebuggerFixture.ReadTestData("debug_panel_surface_cache.json"));

    [Fact]
    public void TheHashOccupancyGraphKeepsThe300NewestPointsInOrder()
    {
        var fixture = CreateFixture();
        var history = string.Join(",", Enumerable.Range(0, 310).Select(i => (i / 1000.0).ToString(System.Globalization.CultureInfo.InvariantCulture)));

        fixture.ReceiveValues("{\"GI\": {\"hashOccupancy\": [" + history + "]}}");

        var graph = fixture.Debugger.Panels.Single(t => t.Name == "GI").Widgets.OfType<LineGraphWidgetViewModel>().Single();
        Assert.Equal(300, graph.Length);
        Assert.Equal(300, graph.Points.Count);
        Assert.Equal(0.010f, graph.Points[0], 5);
        Assert.Equal(0.309f, graph.Points[^1], 5);
    }

    [Fact]
    public void ClickingTheSceneViewWritesTheSelectedPixelWithTwoDebugSetWidgets()
    {
        var fixture = CreateFixture();
        var handler = new ScenePickHandler(new SelectionService(), () => true, fixture.Debugger);

        handler.OnClicked(128, 160);

        var sent = fixture.Channel.Sent<DebugSetWidget>();
        Assert.Equal(2, sent.Count);
        Assert.Equal(("GI", "selectedPixelX", 128), (sent[0].Panel, sent[0].Widget, sent[0].Value!.GetValue<int>()));
        Assert.Equal(("GI", "selectedPixelY", 160), (sent[1].Panel, sent[1].Widget, sent[1].Value!.GetValue<int>()));
    }

    [Fact]
    public void ClickingWhileDisconnectedSendsNothing()
    {
        var fixture = CreateFixture();
        var handler = new ScenePickHandler(new SelectionService(), () => false, fixture.Debugger);

        handler.OnClicked(1, 2);

        Assert.Empty(fixture.Channel.Sent<DebugSetWidget>());
    }
}
