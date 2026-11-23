using SDEngine.Editor.Core.Debugger;
using Xunit;

namespace SDEngine.Editor.Tests.Debugger;

// FR-DBG-02 の受け入れ条件 3。「Display Stats」パネルは登録の仕組み（FR-DBG-01）の組み立てがそのまま作る。
// C++ のテスト（DisplayStatsPanelTests）と同じ定義（Tests/Data/Debugger/debug_panel_display_stats.json。D-TST-09）を使う。
public sealed class DisplayStatsViewModelTests
{
    [Fact]
    public void History_graph_has_as_many_points_as_the_history_length()
    {
        var fixture = DebuggerFixture.CreateWithDefinitions(DebuggerFixture.ReadTestData("debug_panel_display_stats.json"));
        var panel = fixture.Debugger.Panels.Single(tab => tab.Name == "Display Stats");
        var graphs = panel.Widgets.OfType<LineGraphWidgetViewModel>().ToList();
        Assert.Equal(2, graphs.Count);

        var history = string.Join(",", Enumerable.Range(0, graphs[0].Length).Select(index => (index * 0.5).ToString(System.Globalization.CultureInfo.InvariantCulture)));
        fixture.ReceiveValues("{\"Display Stats\": {\"CPU_history\": [" + history + "], \"GPU_history\": [" + history + "]}}");

        foreach (var graph in graphs)
        {
            Assert.Equal(graph.Length, graph.Points.Count);
        }
    }

    [Fact]
    public void History_longer_than_the_graph_keeps_the_newest_points()
    {
        var fixture = DebuggerFixture.CreateWithDefinitions(DebuggerFixture.ReadTestData("debug_panel_display_stats.json"));
        var panel = fixture.Debugger.Panels.Single(tab => tab.Name == "Display Stats");
        var graph = panel.Widgets.OfType<LineGraphWidgetViewModel>().First();

        var history = string.Join(",", Enumerable.Range(0, graph.Length + 5));
        fixture.ReceiveValues("{\"Display Stats\": {\"CPU_history\": [" + history + "]}}");

        Assert.Equal(graph.Length, graph.Points.Count);
        Assert.Equal(graph.Length + 4, graph.Points[^1]);
    }

    [Fact]
    public void FPS_CPU_and_GPU_show_the_received_numbers()
    {
        var fixture = DebuggerFixture.CreateWithDefinitions(DebuggerFixture.ReadTestData("debug_panel_display_stats.json"));
        fixture.ReceiveValues("""{"Display Stats": {"FPS": 59.94, "CPU": 16.5, "GPU": 8.25}}""");
        var panel = fixture.Debugger.Panels.Single(tab => tab.Name == "Display Stats");
        var texts = panel.Widgets.OfType<ReadOnlyValueWidgetViewModel>().ToDictionary(value => value.Name, value => value.Text);
        Assert.Contains("59.94", texts["FPS"]);
        Assert.Contains("16.5", texts["CPU"]);
        Assert.Contains("8.25", texts["GPU"]);
    }
}
