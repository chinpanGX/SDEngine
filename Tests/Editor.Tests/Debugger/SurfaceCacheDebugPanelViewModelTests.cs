using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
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

    private static Picked Click(int x, int y, string? guid = null) =>
        new() { Guid = guid is null ? null : JsonValue.Create(guid), X = x, Y = y };

    [Fact]
    public void ClickingTheSceneViewWritesTheSelectedPixelWithTwoDebugSetWidgets()
    {
        var fixture = CreateFixture();
        var handler = new ScenePickHandler(new SelectionService(), () => true, fixture.Debugger);

        // 何にも当たらなかったクリックでも、座標は書く（D-EDT-40）。
        handler.OnPicked(Click(128, 160));

        var sent = fixture.Channel.Sent<DebugSetWidget>();
        Assert.Equal(2, sent.Count);
        Assert.Equal(("GI", "selectedPixelX", 128), (sent[0].Panel, sent[0].Widget, sent[0].Value!.GetValue<int>()));
        Assert.Equal(("GI", "selectedPixelY", 160), (sent[1].Panel, sent[1].Widget, sent[1].Value!.GetValue<int>()));
    }

    [Fact]
    public void ClickingAnEntityAlsoWritesTheSelectedPixelAndSelectsIt()
    {
        var fixture = CreateFixture();
        var selection = new SelectionService();
        var id = EntityId.NewId();
        var handler = new ScenePickHandler(selection, () => true, fixture.Debugger);

        handler.OnPicked(Click(3, 4, id.ToString()));

        Assert.Equal(2, fixture.Channel.Sent<DebugSetWidget>().Count);
        Assert.Equal(id, selection.Primary);
    }

    [Fact]
    public void ClickingWhileTheGiPanelIsNotOpenSendsNothing()
    {
        var hidden = CreateFixture();
        hidden.Debugger.IsVisible = false;
        new ScenePickHandler(new SelectionService(), () => true, hidden.Debugger).OnPicked(Click(1, 2));
        Assert.Empty(hidden.Channel.Sent<DebugSetWidget>());

        var otherTab = CreateFixture();
        otherTab.Debugger.SelectedPanel = null;
        new ScenePickHandler(new SelectionService(), () => true, otherTab.Debugger).OnPicked(Click(1, 2));
        Assert.Empty(otherTab.Channel.Sent<DebugSetWidget>());
    }

    [Fact]
    public void ClickingWhileDisconnectedSendsNothing()
    {
        var fixture = CreateFixture();
        var handler = new ScenePickHandler(new SelectionService(), () => false, fixture.Debugger);

        handler.OnPicked(Click(1, 2));

        Assert.Empty(fixture.Channel.Sent<DebugSetWidget>());
    }
}
