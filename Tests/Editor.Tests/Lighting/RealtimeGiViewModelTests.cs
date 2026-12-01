using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Debugger;
using SDEngine.Editor.Core.Lighting;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Tests.Debugger;
using Xunit;

namespace SDEngine.Editor.Tests.Lighting;

/// <summary>
/// Lighting ウィンドウの Realtime GI の節（FR-LGT-02）。値は Rendering Debugger の GI パネルと同じ <c>DebugValues</c> から作り、
/// Reset Cache は GI パネルの <c>resetCache</c> を <c>DebugSetWidget</c> で押す（D-EDT-16）。
/// </summary>
public sealed class RealtimeGiViewModelTests
{
    private const string GiValues =
        "{\"GI\": {\"hashOccupancy\": [0.2, 0.38], \"patches\": \"99614 / 262144\", \"allocateMs\": 0.12, \"traceMs\": 1.40, \"resolveMs\": 0.35}}";

    private static DebuggerFixture CreateFixture() =>
        DebuggerFixture.CreateWithDefinitions(DebuggerFixture.ReadTestData("debug_panel_surface_cache.json"));

    private static RenderPipelineAssetDocument PipelineWith(params string[] features) =>
        new(values: new RenderPipelineAssetValues { RendererFeatures = [.. features.Select(name => new RendererFeature(name))] });

    [Fact]
    public void RealtimeGiShowsTheSameValuesAsTheGiPanel()
    {
        var fixture = CreateFixture();
        var realtimeGi = new RealtimeGiViewModel(fixture.Debugger, PipelineWith("Surface Cache GI"));
        realtimeGi.IsActive = true;

        fixture.ReceiveValues(GiValues);

        var giPanel = fixture.Debugger.Panels.Single(panel => panel.Name == "GI");
        string Text(string name) => giPanel.Widgets.OfType<ReadOnlyValueWidgetViewModel>().Single(widget => widget.Name == name).Text;
        var occupancy = giPanel.Widgets.OfType<LineGraphWidgetViewModel>().Single();
        Assert.Equal(0.38f, occupancy.Points[^1], 5);
        Assert.Equal("38 %", realtimeGi.HashOccupancyText);
        Assert.Equal(Text("patches"), realtimeGi.PatchesText);
        Assert.Equal("99614 / 262144", realtimeGi.PatchesText);
        Assert.Equal($"Allocate {Text("allocateMs")}   Trace {Text("traceMs")}   Resolve {Text("resolveMs")}", realtimeGi.PassTimesText);
        Assert.Equal("Allocate 0.12 ms   Trace 1.4 ms   Resolve 0.35 ms", realtimeGi.PassTimesText);
        Assert.Equal("Enabled", realtimeGi.RendererFeatureText);
    }

    [Fact]
    public void ResetCachePressesTheGiPanelButton()
    {
        var fixture = CreateFixture();
        var realtimeGi = new RealtimeGiViewModel(fixture.Debugger, PipelineWith("Surface Cache GI"));

        realtimeGi.ResetCacheCommand.Execute(null);

        var sent = Assert.Single(fixture.Channel.Sent<DebugSetWidget>());
        Assert.Equal(("GI", "resetCache", true), (sent.Panel, sent.Widget, sent.Value!.GetValue<bool>()));
        Assert.Equal(fixture.Debugger.Revision, sent.Revision);
    }

    [Fact]
    public void TheRendererFeatureIsNotAddedWhenTheAssetDoesNotListIt()
    {
        var fixture = CreateFixture();
        var pipeline = PipelineWith("Screen Space Ambient Occlusion");
        var realtimeGi = new RealtimeGiViewModel(fixture.Debugger, pipeline);
        Assert.Equal("Not Added", realtimeGi.RendererFeatureText);
        Assert.Equal("Not Added", new RealtimeGiViewModel(fixture.Debugger, null).RendererFeatureText);

        RenderPipelineAssetCommands.Set(pipeline, "Renderer Features", values => values with { RendererFeatures = [new("Surface Cache GI")] }).Do();

        Assert.Equal("Enabled", realtimeGi.RendererFeatureText);
    }

    // D-EDT-41: アセットに並んでいて、有効の印が外れていれば Disabled を出す。
    [Fact]
    public void TheRendererFeatureIsDisabledWhenTheAssetMarksItDisabled()
    {
        var fixture = CreateFixture();
        var pipeline = PipelineWith("Surface Cache GI");
        var realtimeGi = new RealtimeGiViewModel(fixture.Debugger, pipeline);
        Assert.Equal("Enabled", realtimeGi.RendererFeatureText);

        RenderPipelineAssetCommands.Set(pipeline, "Renderer Features", values => values with { RendererFeatures = [new("Surface Cache GI", false)] }).Do();

        Assert.Equal("Disabled", realtimeGi.RendererFeatureText);
    }

    [Fact]
    public void TheGiPanelStaysSubscribedWhileEitherTheDebuggerOrTheSectionShowsIt()
    {
        var fixture = CreateFixture();
        var realtimeGi = new RealtimeGiViewModel(fixture.Debugger, PipelineWith("Surface Cache GI"));
        fixture.Debugger.IsVisible = false;
        Assert.Empty(fixture.Channel.LastSent<DebugSubscribe>().Panels);

        realtimeGi.IsActive = true;
        Assert.Equal(["GI"], fixture.Channel.LastSent<DebugSubscribe>().Panels);

        fixture.Debugger.IsVisible = true;
        realtimeGi.IsActive = false;
        Assert.Equal(["GI"], fixture.Channel.LastSent<DebugSubscribe>().Panels);

        fixture.Debugger.IsVisible = false;
        Assert.Empty(fixture.Channel.LastSent<DebugSubscribe>().Panels);
    }

    [Fact]
    public void ValuesAreNotShownWhileTheSectionIsClosed()
    {
        var fixture = CreateFixture();
        var realtimeGi = new RealtimeGiViewModel(fixture.Debugger, PipelineWith("Surface Cache GI"));

        fixture.ReceiveValues(GiValues);

        Assert.Equal("", realtimeGi.PatchesText);
    }

    [Fact]
    public void OpenRenderingDebuggerOpensThePanelAndSelectsTheGiTab()
    {
        var fixture = DebuggerFixture.Create();
        var other = "{\"name\": \"Display\", \"widgets\": []}";
        fixture.ReceiveDefinitions("[" + other + "," + DebuggerFixture.ReadTestData("debug_panel_surface_cache.json") + "]");
        Assert.Equal("Display", fixture.Debugger.SelectedPanel!.Name);
        var opened = 0;
        var realtimeGi = new RealtimeGiViewModel(fixture.Debugger, PipelineWith("Surface Cache GI"), () => opened++);

        realtimeGi.OpenRenderingDebuggerCommand.Execute(null);

        Assert.Equal(1, opened);
        Assert.Equal("GI", fixture.Debugger.SelectedPanel!.Name);
    }
}
