using SDEngine.Editor.Core.Debugger;
using SDEngine.Editor.Core.Inspector.Fields;
using Xunit;

namespace SDEngine.Editor.Tests.Debugger;

// Volume デバッグパネルの C# 側。「Volume」パネルは、登録の仕組みの組み立てがそのまま作るので、パネル専用の
// ファイルは足さない。C++ のテスト（VolumeDebugPanelTests）が出す形と、数値（0.36、0.816、0.772）の定義と値で、
// 表の ViewModel が同じ値を持ち、小数 3 桁に丸めて表示することを確かめる。
public sealed class VolumeDebugPanelViewModelTests
{
    private const string Definition = """
        {"name": "Volume", "widgets": [
          {"name": "camera", "ftype": "enum", "enum": "VolumeCamera", "enumValues": ["Main Camera", "Scene View"]},
          {"name": "component", "ftype": "enum", "enum": "VolumeComponentType", "enumValues": ["DummyOverrideA", "DummyOverrideB"]},
          {"name": "volumes", "widget": "table", "columns": [
            {"name": "name", "ftype": "string"}, {"name": "mode", "ftype": "string"}, {"name": "priority", "ftype": "float"},
            {"name": "weight", "ftype": "float"}, {"name": "influence", "ftype": "float"}, {"name": "note", "ftype": "string"},
            {"name": "entity", "ftype": "string"}, {"name": "has_component", "ftype": "bool"}]},
          {"name": "parameters", "widget": "table", "columns": [
            {"name": "parameter", "ftype": "string"}, {"name": "source", "ftype": "string"},
            {"name": "value", "ftype": "string"}, {"name": "override", "ftype": "bool"}]}
        ]}
        """;

    private const string Values = """
        {"Volume": {
          "camera": "Main Camera",
          "component": "DummyOverrideA",
          "volumes": [
            ["Global Volume", "Global", 0.0, 1.0, 1.0, "", "00000000000000000000000000000001", true],
            ["Hall_Box", "Local", 10.0, 1.0, 0.36000001430511475, "in blend range", "00000000000000000000000000000002", false]
          ],
          "parameters": [
            ["strength", "Default", 1.0, null],
            ["strength", "Global Volume", 0.6000000238418579, true],
            ["strength", "Hall_Box", 1.2000000476837158, true],
            ["strength", "Result", 0.8160000443458557, null],
            ["amount", "Default", 0.699999988079071, null],
            ["amount", "Global Volume", "-", false],
            ["amount", "Hall_Box", 0.8999999761581421, true],
            ["amount", "Result", 0.7720000147819519, null],
            ["tint", "Result", "#FFFFFF", null]
          ]
        }}
        """;

    [Fact]
    public void The_tables_hold_the_received_values_rounded_to_three_decimals()
    {
        var fixture = DebuggerFixture.CreateWithDefinitions(Definition);
        fixture.ReceiveValues(Values);
        var panel = fixture.Debugger.Panels.Single(tab => tab.Name == "Volume");

        Assert.Equal(["Main Camera", "Scene View"], Assert.IsType<EnumFieldViewModel>(panel.Widgets[0]).Choices);
        Assert.Equal(["DummyOverrideA", "DummyOverrideB"], Assert.IsType<EnumFieldViewModel>(panel.Widgets[1]).Choices);
        Assert.Equal("Main Camera", ((EnumFieldViewModel)panel.Widgets[0]).Value);
        Assert.Equal("DummyOverrideA", ((EnumFieldViewModel)panel.Widgets[1]).Value);

        var volumes = Assert.IsType<TableWidgetViewModel>(panel.Widgets[2]);
        Assert.Equal(2, volumes.Rows.Count);
        Assert.Equal(["Global Volume", "Global", "0", "1", "1", "", "00000000000000000000000000000001", "True"], volumes.Rows[0]);
        Assert.Equal(["Hall_Box", "Local", "10", "1", "0.36", "in blend range", "00000000000000000000000000000002", "False"], volumes.Rows[1]);

        var parameters = Assert.IsType<TableWidgetViewModel>(panel.Widgets[3]);
        Assert.Equal(9, parameters.Rows.Count);
        Assert.Equal(["strength", "Result", "0.816", ""], parameters.Rows[3]);
        Assert.Equal(["strength", "Hall_Box", "1.2", "True"], parameters.Rows[2]);
        Assert.Equal(["amount", "Default", "0.7", ""], parameters.Rows[4]);
        Assert.Equal(["amount", "Global Volume", "-", "False"], parameters.Rows[5]);
        Assert.Equal(["amount", "Result", "0.772", ""], parameters.Rows[7]);
        Assert.Equal(["tint", "Result", "#FFFFFF", ""], parameters.Rows[8]);
    }
}
