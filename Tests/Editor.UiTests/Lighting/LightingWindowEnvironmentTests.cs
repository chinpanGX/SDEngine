using Xunit;

namespace SDEngine.Editor.UiTests;

// FR-LGT-01（L2）。Lighting ウィンドウの Environment に、Sky、Sun Source、Environment の強さ、Reflection の強さが、この順で並ぶ。
// 操作は UI Automation のパターンだけ（本物のマウスとキーボードは使わない）。
public sealed class LightingWindowEnvironmentTests
{
    private static readonly string[] Ids =
    [
        "Lighting.Environment.Sky",
        "Lighting.Environment.SunSource",
        "Lighting.Environment.EnvironmentIntensity",
        "Lighting.Environment.ReflectionIntensity",
    ];

    [Fact]
    public void Environment_has_the_four_items_in_order()
    {
        using var app = EditorApp.Launch(testScene: "Tests/Scenes/lighting_environment.scene");
        RenderGraphViewerAppExtensions.ShowPanelTab(app, "Lighting");

        var tops = Ids.Select(id =>
        {
            var element = app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId(id));
            Assert.NotNull(element);
            return element.BoundingRectangle.Top;
        }).ToList();

        Assert.Equal(tops.Order(), tops);
        app.CloseNormally();
    }
}
