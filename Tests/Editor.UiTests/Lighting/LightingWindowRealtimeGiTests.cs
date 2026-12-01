using FlaUI.Core.AutomationElements;
using Xunit;

namespace SDEngine.Editor.UiTests;

// Lighting ウィンドウの Realtime GI の節（FR-LGT-02、L2）。Window メニューから開いた Lighting ウィンドウに、節と 4 つの値と
// 2 つのボタンの要素がそろう（値が GI パネルと合うかは ViewModel のテストで見る）。操作は UI Automation のパターンだけ。
public sealed class LightingWindowRealtimeGiTests
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(10);

    private static readonly string[] Ids =
    [
        "Lighting.RealtimeGi",
        "Lighting.RealtimeGi.RendererFeature",
        "Lighting.RealtimeGi.HashOccupancy",
        "Lighting.RealtimeGi.Patches",
        "Lighting.RealtimeGi.PassTimes",
        "Lighting.RealtimeGi.ResetCache",
        "Lighting.RealtimeGi.OpenRenderingDebugger",
    ];

    [DesktopFact]
    public void Realtime_gi_section_has_its_items()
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
