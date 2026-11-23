using SDEngine.Editor.Core.Debugger;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Protocol;
using Xunit;

namespace SDEngine.Editor.Tests.Debugger;

// FR-DBG-01 の受け入れ条件 1、2 の C# 側。定義は、C++ のテスト（DebugPanelRegistryTests）と共有のデータ
// （Tests/Data/Debugger/debug_panel_dummy.json。D-TST-09）。
public sealed class RenderingDebuggerViewModelTests
{
    [Fact]
    public void Panel_definitions_become_tabs_and_widgets_in_order()
    {
        var debugger = DebuggerFixture.WithDefinitions(DebuggerFixture.ReadTestData("debug_panel_dummy.json"));
        var panel = debugger.Panels.Single(tab => tab.Name == "Dummy");
        Assert.Collection(
            panel.Widgets,
            widget => Assert.IsType<FloatFieldViewModel>(widget),
            widget => Assert.IsType<ButtonWidgetViewModel>(widget),
            widget => Assert.Equal(8, Assert.IsType<LineGraphWidgetViewModel>(widget).Length));
        // meta（min、max）は、型情報と同じ部品が読む。
        var exposure = (FloatFieldViewModel)panel.Widgets[0];
        Assert.Equal(0f, exposure.Minimum);
        Assert.Equal(4f, exposure.Maximum);
        Assert.Same(panel, debugger.SelectedPanel);
    }

    [Fact]
    public void Stale_revision_makes_the_editor_fetch_the_definitions_again()
    {
        var fixture = DebuggerFixture.CreateWithDefinitions(DebuggerFixture.ReadTestData("debug_panel_dummy.json"), revision: 3);
        var queriesBefore = fixture.Channel.SentEnvelopes.Count(envelope => envelope.Type == DebugGetPanels.MessageType);

        fixture.Channel.RaiseMessage(
            Envelope.Create(EnvelopeKind.Event, StaleRevision.MessageType, new StaleRevision { Revision = 4 }));

        var queries = fixture.Channel.SentEnvelopes.Where(envelope => envelope.Type == DebugGetPanels.MessageType).ToList();
        Assert.Equal(queriesBefore + 1, queries.Count);
        Assert.Equal(EnvelopeKind.Query, queries[^1].Kind);

        // 取り直した定義の版を、以降の書き込みに付ける。
        fixture.ReceiveDefinitions(DebuggerFixture.ReadTestData("debug_panel_dummy.json"), revision: 4);
        Assert.Equal(4, fixture.Debugger.Revision);
        ((FloatFieldViewModel)fixture.Debugger.Panels[0].Widgets[0]).Commit(2f);
        Assert.Equal(4, fixture.Channel.LastSent<DebugSetWidget>().Revision);
    }

    [Fact]
    public void DebugPanelsChanged_fetches_the_definitions_again()
    {
        var fixture = DebuggerFixture.Create();
        fixture.Channel.RaiseMessage(
            Envelope.Create(EnvelopeKind.Event, DebugPanelsChanged.MessageType, new DebugPanelsChanged { Revision = 2 }));
        Assert.Single(fixture.Channel.Sent<DebugGetPanels>().Skip(1));
    }

    [Fact]
    public void RuntimeReady_fetches_the_definitions()
    {
        var channel = new Fakes.FakeRuntimeChannel(connected: true);
        using var router = new SDEngine.Editor.Core.Sync.RuntimeEventRouter(channel);
        var debugger = new RenderingDebuggerViewModel(channel);
        debugger.Attach(router);
        // つながっているので、すぐ 1 回取りに行く。
        Assert.Single(channel.Sent<DebugGetPanels>());

        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, RuntimeReady.MessageType, new RuntimeReady()));
        Assert.Equal(2, channel.Sent<DebugGetPanels>().Count);
    }

    [Fact]
    public void The_selected_visible_panel_is_subscribed_and_nothing_is_subscribed_while_hidden()
    {
        var fixture = DebuggerFixture.CreateWithDefinitions(DebuggerFixture.ReadTestData("debug_panel_dummy.json"));
        Assert.Equal(["Dummy"], fixture.Channel.LastSent<DebugSubscribe>().Panels);

        fixture.Debugger.IsVisible = false;
        Assert.Empty(fixture.Channel.LastSent<DebugSubscribe>().Panels);

        fixture.Debugger.IsVisible = true;
        Assert.Equal(["Dummy"], fixture.Channel.LastSent<DebugSubscribe>().Panels);
    }

    [Fact]
    public void Values_are_applied_to_the_widgets_without_sending_them_back()
    {
        var fixture = DebuggerFixture.CreateWithDefinitions(DebuggerFixture.ReadTestData("debug_panel_dummy.json"));
        fixture.ReceiveValues("""{"Dummy": {"exposure": 2.5, "history": [0, 1, 2, 3, 4, 5, 6, 7, 8, 9]}}""");

        var panel = fixture.Debugger.Panels[0];
        Assert.Equal(2.5f, ((FloatFieldViewModel)panel.Widgets[0]).Value);
        // 点の数は、履歴の長さ（8）に収まる。古い点から捨てる。
        var graph = (LineGraphWidgetViewModel)panel.Widgets[2];
        Assert.Equal(8, graph.Points.Count);
        Assert.Equal(2f, graph.Points[0]);
        Assert.Empty(fixture.Channel.Sent<DebugSetWidget>());
    }

    [Fact]
    public void Values_for_an_old_revision_are_ignored()
    {
        var fixture = DebuggerFixture.CreateWithDefinitions(DebuggerFixture.ReadTestData("debug_panel_dummy.json"), revision: 2);
        fixture.ReceiveValues("""{"Dummy": {"exposure": 3}}""", revision: 1);
        Assert.Equal(0f, ((FloatFieldViewModel)fixture.Debugger.Panels[0].Widgets[0]).Value);
    }

    [Fact]
    public void Changing_a_widget_sends_DebugSetWidget_with_the_revision()
    {
        var fixture = DebuggerFixture.CreateWithDefinitions(DebuggerFixture.ReadTestData("debug_panel_dummy.json"), revision: 5);
        ((FloatFieldViewModel)fixture.Debugger.Panels[0].Widgets[0]).Commit(9f);

        var sent = fixture.Channel.LastSent<DebugSetWidget>();
        Assert.Equal("Dummy", sent.Panel);
        Assert.Equal("exposure", sent.Widget);
        Assert.Equal(5, sent.Revision);
        // min、max（0〜4）に丸めた値を送る。
        Assert.Equal(4f, sent.Value!.GetValue<float>());
        Assert.Equal(EnvelopeKind.Command, fixture.Channel.SentEnvelopes[^1].Kind);
    }

    [Fact]
    public void The_button_sends_DebugInvoke_with_the_revision()
    {
        var fixture = DebuggerFixture.CreateWithDefinitions(DebuggerFixture.ReadTestData("debug_panel_dummy.json"), revision: 6);
        var button = (ButtonWidgetViewModel)fixture.Debugger.Panels[0].Widgets[1];
        button.InvokeCommand.Execute(null);

        var sent = fixture.Channel.LastSent<DebugInvoke>();
        Assert.Equal(("Dummy", "reset", 6), (sent.Panel, sent.Widget, sent.Revision));
    }

    [Fact]
    public void The_panel_is_disabled_while_the_runtime_is_stopped_and_keeps_the_last_values()
    {
        var fixture = DebuggerFixture.CreateWithDefinitions(DebuggerFixture.ReadTestData("debug_panel_dummy.json"));
        fixture.ReceiveValues("""{"Dummy": {"exposure": 2}}""");
        Assert.True(fixture.Debugger.IsRuntimeAvailable);

        fixture.Channel.RaiseDisconnected();
        Assert.False(fixture.Debugger.IsRuntimeAvailable);
        Assert.Equal(2f, ((FloatFieldViewModel)fixture.Debugger.Panels[0].Widgets[0]).Value);

        fixture.Channel.RaiseConnected();
        Assert.True(fixture.Debugger.IsRuntimeAvailable);
    }

    [Fact]
    public void Widgets_of_every_kind_are_built_in_order_and_the_selected_panel_survives_a_refetch()
    {
        const string definitions = """
            [
              {"name": "A", "widgets": [
                {"name": "mode", "ftype": "enum", "enum": "Mode", "enumValues": ["Off", "On"]},
                {"name": "flag", "ftype": "bool", "visibleIf": {"op": "==", "field": "mode", "value": "On"}},
                {"name": "count", "ftype": "int", "meta": {"min": 1, "max": 9}},
                {"name": "fps", "widget": "readonly", "ftype": "float", "meta": {"unit": "fps"}},
                {"name": "rows", "widget": "table", "columns": [{"name": "pass", "ftype": "string"}, {"name": "ms", "ftype": "float"}]},
                {"name": "matrix", "widget": "renderGraphMatrix"}
              ]},
              {"name": "B", "widgets": []}
            ]
            """;
        var fixture = DebuggerFixture.CreateWithDefinitions(definitions);
        Assert.Equal(["A", "B"], fixture.Debugger.Panels.Select(panel => panel.Name));
        var panel = fixture.Debugger.Panels[0];
        // renderGraphMatrix は Render Graph Viewer（FR-DBG-04）になる。
        Assert.Collection(
            panel.Widgets,
            widget => Assert.Equal(["Off", "On"], Assert.IsType<EnumFieldViewModel>(widget).Choices),
            widget => Assert.IsType<BoolFieldViewModel>(widget),
            widget => Assert.IsType<IntFieldViewModel>(widget),
            widget => Assert.IsType<ReadOnlyValueWidgetViewModel>(widget),
            widget => Assert.IsType<TableWidgetViewModel>(widget),
            widget => Assert.IsType<RenderGraphViewerViewModel>(widget));

        // enum の既定値は最初の値。visibleIf は、別のウィジェットの値で評価する。
        var mode = (EnumFieldViewModel)panel.Widgets[0];
        var flag = (BoolFieldViewModel)panel.Widgets[1];
        Assert.Equal("Off", mode.Value);
        Assert.False(flag.IsVisible);
        fixture.ReceiveValues("""{"A": {"mode": "On", "fps": 59.94, "rows": [["Gbuffer", 1.5], ["Lighting", 2]]}}""");
        Assert.True(flag.IsVisible);
        Assert.Equal("59.94 fps", ((ReadOnlyValueWidgetViewModel)panel.Widgets[3]).Text);
        var table = (TableWidgetViewModel)panel.Widgets[4];
        Assert.Equal(["Gbuffer", "1.5"], table.Rows[0]);
        Assert.Equal(["Lighting", "2"], table.Rows[1]);

        fixture.Debugger.SelectedPanel = fixture.Debugger.Panels[1];
        fixture.ReceiveDefinitions(definitions, revision: 2);
        Assert.Equal("B", fixture.Debugger.SelectedPanel!.Name);
    }

    [Fact]
    public void A_broken_panel_definition_is_skipped_and_the_others_are_built()
    {
        var debugger = DebuggerFixture.WithDefinitions(
            """[{"name": "Bad", "widgets": [{"name": "x", "widget": "unknown"}]}, {"name": "Good", "widgets": []}]""");
        Assert.Equal(["Good"], debugger.Panels.Select(panel => panel.Name));
    }

    [Fact]
    public void Nothing_is_sent_while_the_channel_is_not_connected()
    {
        var channel = new Fakes.FakeRuntimeChannel(connected: false);
        var debugger = new RenderingDebuggerViewModel(channel);
        debugger.RequestPanels();
        debugger.IsVisible = false;
        Assert.Empty(channel.SentEnvelopes);
    }
}
