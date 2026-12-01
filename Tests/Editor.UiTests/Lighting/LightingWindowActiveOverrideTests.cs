using FlaUI.Core.AutomationElements;
using Xunit;

namespace SDEngine.Editor.UiTests;

// Lighting ウィンドウの Active Override の節（FR-LGT-03、L2）。Window メニューから開いた Lighting ウィンドウに、節と
// From、値の一覧、Edit in Inspector の要素がそろう（値が VolumeStack と合うかは ViewModel のテストで見る）。
// 操作は UI Automation のパターンだけ。
public sealed class LightingWindowActiveOverrideTests
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(10);

    private static readonly string[] Ids =
    [
        "Lighting.ActiveOverride",
        "Lighting.ActiveOverride.From",
        "Lighting.ActiveOverride.Values",
        "Lighting.ActiveOverride.EditInInspector",
    ];

    [DesktopFact]
    public void Active_override_section_has_its_items()
    {
        using var app = EditorApp.Launch(testScene: "Tests/Scenes/lighting_environment.scene");
        app.WaitForElementAnywhere("Menu.Window", s_wait)!.AsMenuItem().Expand();
        app.WaitForElementAnywhere("Menu.Rendering", s_wait)!.AsMenuItem().Expand();
        app.WaitForElementAnywhere("Menu.Lighting", s_wait)!.AsMenuItem().Invoke();

        foreach (var id in Ids)
        {
            Assert.True(app.WaitForElementAnywhere(id, s_wait) != null, id);
        }
        app.CloseNormally();
    }
}
