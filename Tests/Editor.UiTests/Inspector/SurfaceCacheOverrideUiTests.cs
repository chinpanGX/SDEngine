using FlaUI.Core.AutomationElements;
using Xunit;

namespace SDEngine.Editor.UiTests;

// SCGI のオーバーライド（FR-GI-05）: Volume の Inspector の Add Override から Surface Cache Global Illumination を足すと、
// 9 項目の要素がそろう（画素は判定しない）。シーンは VolumeInspectorUiTests と同じ volume_inspector.scene。
public class SurfaceCacheOverrideUiTests
{
    private const string Scene = "Tests/Scenes/volume_inspector.scene";
    private const string Type = "SurfaceCacheGlobalIllumination";

    [DesktopFact]
    public void Adding_surface_cache_GI_shows_its_nine_fields()
    {
        using var app = EditorApp.Launch(testScene: Scene, select: "Global Volume");
        var inspector = app.Inspector();
        var timeout = TimeSpan.FromSeconds(10);

        inspector.Invoke("Inspector.Volume.AddOverride");
        var category = app.WaitForElementAnywhere("AddOverride_Category_Lighting", timeout);
        Assert.NotNull(category);
        category.AsButton().Invoke();
        var item = app.WaitForElementAnywhere($"AddOverride_Item_{Type}", timeout);
        Assert.NotNull(item);
        item.AsButton().Invoke();

        Assert.NotNull(app.WaitForElementAnywhere($"Inspector.{Type}.Header", timeout));
        Assert.Equal(
            ["State", "Intensity", "Quality", "Size", "Distance Fallback", "Sample Count", "Warm Up Sample Multiplier",
             "Temporal Smoothing", "Patch Budget"],
            inspector.RowLabels(Type));
        // 自動化 ID のフィールド名は、schema.json と同じ camelCase
        foreach (var field in new[] { "state", "intensity", "quality", "size", "distanceFallback", "sampleCount",
                                      "warmUpSampleMultiplier", "temporalSmoothing", "patchBudget" })
        {
            Assert.True(inspector.Exists($"Inspector.{Type}.{field}"), field);
            Assert.True(inspector.Exists($"Inspector.{Type}.{field}.Override"), field);
        }
        app.CloseNormally();
    }
}
