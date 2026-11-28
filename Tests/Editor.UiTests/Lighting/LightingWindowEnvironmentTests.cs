using FlaUI.Core.AutomationElements;
using Xunit;

namespace SDEngine.Editor.UiTests;

// Lighting ウィンドウの Environment（L2）。Window メニューから開いた Lighting ウィンドウの Environment に、Sky、Sun Source、Environment の強さ、Reflection の強さが、
// この名前で、この順に並ぶ。操作は UI Automation のパターンだけ（本物のマウスとキーボードは使わない）。
public sealed class LightingWindowEnvironmentTests
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(10);

    private static readonly (string Id, string Name)[] Items =
    [
        ("Lighting.Environment.Sky", "Sky"),
        ("Lighting.Environment.SunSource", "Sun Source"),
        ("Lighting.Environment.EnvironmentIntensity", "Environment Intensity"),
        ("Lighting.Environment.ReflectionIntensity", "Reflection Intensity"),
    ];

    [DesktopFact]
    public void Environment_has_the_four_items_in_order()
    {
        using var app = EditorApp.Launch(testScene: "Tests/Scenes/lighting_environment.scene");
        app.WaitForElementAnywhere("Menu.Window", s_wait)!.AsMenuItem().Expand();
        app.WaitForElementAnywhere("Menu.Rendering", s_wait)!.AsMenuItem().Expand();
        app.WaitForElementAnywhere("Menu.Lighting", s_wait)!.AsMenuItem().Invoke();

        var found = Items.Select(item =>
        {
            var element = app.WaitForElementAnywhere(item.Id, s_wait);
            Assert.True(element != null, item.Id);
            return (element!.Name, element.BoundingRectangle.Top);
        }).ToList();

        Assert.Equal(Items.Select(i => i.Name), found.Select(f => f.Name));
        Assert.Equal(found.Select(f => f.Top).Order(), found.Select(f => f.Top));
        app.CloseNormally();
    }
}
