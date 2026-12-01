using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Debugger;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Lighting;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Tests.Debugger;
using Xunit;

namespace SDEngine.Editor.Tests.Lighting;

/// <summary>
/// Lighting ウィンドウの Active Override の節（FR-LGT-03）。値は Volume パネルの購読ごとのインスタンス
/// （<c>Volume@ActiveOverride</c>）の <c>DebugValues</c> から作り、Rendering Debugger の Volume タブの選択は変えない。
/// </summary>
public sealed class ActiveOverrideViewModelTests
{
    private const string Definition = """
        {"name": "Volume", "widgets": [
          {"name": "camera", "ftype": "enum", "enum": "VolumeCamera", "enumValues": ["Main Camera", "Scene View"]},
          {"name": "component", "ftype": "enum", "enum": "VolumeComponentType", "enumValues": ["SurfaceCacheGlobalIllumination", "DummyOverrideA"]},
          {"name": "volumes", "widget": "table", "columns": [
            {"name": "name", "ftype": "string"}, {"name": "mode", "ftype": "string"}, {"name": "priority", "ftype": "float"},
            {"name": "weight", "ftype": "float"}, {"name": "influence", "ftype": "float"}, {"name": "note", "ftype": "string"},
            {"name": "entity", "ftype": "string"}, {"name": "has_component", "ftype": "bool"}]},
          {"name": "parameters", "widget": "table", "columns": [
            {"name": "parameter", "ftype": "string"}, {"name": "source", "ftype": "string"},
            {"name": "value", "ftype": "string"}, {"name": "override", "ftype": "bool"}]}
        ]}
        """;

    private const string Parameters = """
          "parameters": [
            ["state", "Default", "Enabled", null], ["state", "Result", "Enabled", null],
            ["intensity", "Default", 1.0, null], ["intensity", "Hall_Box", 2.0, true], ["intensity", "Result", 1.3600000143051147, null],
            ["quality", "Default", 0.5, null], ["quality", "Result", 0.5, null],
            ["size", "Default", 64.0, null], ["size", "Result", 64.0, null],
            ["distanceFallback", "Default", 0.0, null], ["distanceFallback", "Result", 0.0, null],
            ["sampleCount", "Default", 4.0, null], ["sampleCount", "Result", 4.0, null],
            ["warmUpSampleMultiplier", "Default", 2.0, null], ["warmUpSampleMultiplier", "Result", 2.0, null],
            ["temporalSmoothing", "Default", 0.8999999761581421, null], ["temporalSmoothing", "Result", 0.8999999761581421, null],
            ["patchBudget", "Default", 1024.0, null], ["patchBudget", "Result", 1024.0, null]
          ]
        """;

    private const string ValuesWithVolumes = """
        {"Volume@ActiveOverride": {
          "camera": "Main Camera",
          "component": "SurfaceCacheGlobalIllumination",
          "volumes": [
            ["Global Volume", "Global", 0.0, 1.0, 1.0, "", "00000000000000000000000000000001", true],
            ["Fog_Box", "Local", 5.0, 1.0, 0.5, "", "00000000000000000000000000000003", false],
            ["Far_Box", "Local", 1.0, 1.0, 0.0, "out of range", "00000000000000000000000000000004", true],
            ["Hall_Box", "Local", 10.0, 1.0, 0.36000001430511475, "in blend range", "00000000000000000000000000000002", true]
          ],
        """ + Parameters + "}}";

    private const string ValuesWithoutVolumes = """
        {"Volume@ActiveOverride": {
          "camera": "Main Camera",
          "component": "SurfaceCacheGlobalIllumination",
          "volumes": [],
          "parameters": [
            ["state", "Default", "Enabled", null],
            ["intensity", "Default", 1.0, null],
            ["quality", "Default", 0.5, null],
            ["size", "Default", 64.0, null],
            ["distanceFallback", "Default", 0.0, null],
            ["sampleCount", "Default", 4.0, null],
            ["warmUpSampleMultiplier", "Default", 2.0, null],
            ["temporalSmoothing", "Default", 0.8999999761581421, null],
            ["patchBudget", "Default", 1024.0, null]
          ]
        }}
        """;

    private static (DebuggerFixture Fixture, ActiveOverrideViewModel ActiveOverride, SelectionService Selection) Create()
    {
        var fixture = DebuggerFixture.CreateWithDefinitions(Definition);
        var selection = new SelectionService();
        // ラベルは Inspector と同じに、ランタイムが書いたリポジトリの schema.json の displayName から引く（D-GI-05 の項目名）。
        var schema = SchemaDocument.Parse(RepoFile.Read("Editor/Editor.Core/Protocol/schema.json"));
        var activeOverride = new ActiveOverrideViewModel(fixture.Debugger, selection, schema) { IsActive = true };
        return (fixture, activeOverride, selection);
    }

    [Fact]
    public void ActiveOverrideShowsTheBlendedScgiValuesAndTheContributingVolumes()
    {
        var (fixture, activeOverride, _) = Create();

        Assert.Contains(ActiveOverrideViewModel.PanelName, fixture.Channel.LastSent<DebugSubscribe>().Panels);
        var setWidget = fixture.Channel.LastSent<DebugSetWidget>();
        Assert.Equal(ActiveOverrideViewModel.PanelName, setWidget.Panel);
        Assert.Equal("component", setWidget.Widget);
        Assert.Equal("SurfaceCacheGlobalIllumination", setWidget.Value?.ToString());

        fixture.ReceiveValues(ValuesWithVolumes);

        Assert.Equal(["Global Volume", "Hall_Box"], activeOverride.ContributingVolumes);
        Assert.Equal("Global Volume, Hall_Box", activeOverride.From);
        Assert.Equal(9, activeOverride.Values.Count);
        Assert.Equal(
            ["State", "Intensity", "Quality", "Size", "Distance Fallback", "Sample Count", "Warm-up Sample Multiplier", "Temporal Smoothing", "Patch Budget"],
            activeOverride.Values.Select(value => value.Label));
        Assert.Equal("Enabled", activeOverride.Value("state"));
        Assert.Equal("1.360", activeOverride.Value("intensity"));
        Assert.Equal("0.900", activeOverride.Value("temporalSmoothing"));
        Assert.Equal("1024.000", activeOverride.Value("patchBudget"));
        Assert.True(activeOverride.EditInInspectorCommand.CanExecute(null));
    }

    [Fact]
    public void EditInInspectorSelectsTheLastAppliedVolume()
    {
        var (fixture, activeOverride, selection) = Create();
        fixture.ReceiveValues(ValuesWithVolumes);

        activeOverride.EditInInspectorCommand.Execute(null);

        Assert.True(EntityId.TryParse("00000000000000000000000000000002", out var hall));
        Assert.Equal([hall], selection.Selected);
        Assert.Equal(hall, selection.Primary);
    }

    [Fact]
    public void WithoutAnyScgiVolumeTheDefaultIsShownAndEditInInspectorIsDisabled()
    {
        var (fixture, activeOverride, _) = Create();

        fixture.ReceiveValues(ValuesWithoutVolumes);

        Assert.Empty(activeOverride.ContributingVolumes);
        Assert.Equal("Default", activeOverride.From);
        Assert.Equal(9, activeOverride.Values.Count);
        Assert.Equal("1.000", activeOverride.Value("intensity"));
        Assert.False(activeOverride.EditInInspectorCommand.CanExecute(null));
    }

    [Fact]
    public void TheVolumeTabOfTheRenderingDebuggerKeepsItsOwnComponent()
    {
        var (fixture, activeOverride, _) = Create();
        fixture.ReceiveValues("""{"Volume": {"component": "DummyOverrideA"}}""");
        fixture.ReceiveValues(ValuesWithVolumes);

        var volumeTab = fixture.Debugger.Panels.Single(panel => panel.Name == "Volume");
        var component = volumeTab.Widgets.OfType<EnumFieldViewModel>().Single(widget => widget.Name == "component");
        Assert.Equal("DummyOverrideA", component.Value);
        Assert.All(fixture.Channel.Sent<DebugSetWidget>(), sent => Assert.Equal(ActiveOverrideViewModel.PanelName, sent.Panel));
        Assert.Equal("1.360", activeOverride.Value("intensity"));
    }

    [Fact]
    public void TheSubscriptionIsDroppedWhenTheSectionIsHidden()
    {
        var (fixture, activeOverride, _) = Create();

        activeOverride.IsActive = false;

        Assert.DoesNotContain(ActiveOverrideViewModel.PanelName, fixture.Channel.LastSent<DebugSubscribe>().Panels);
    }
}
