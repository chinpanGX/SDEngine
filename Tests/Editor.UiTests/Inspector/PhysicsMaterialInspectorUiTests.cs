using Xunit;

namespace SDEngine.Editor.UiTests;

// Physics Material（.physicMaterial）を選ぶと、Inspector に 5 つの項目が出る。本物の Editor.exe を、見本の使い捨てのコピーで --select-asset 起動する。
public class PhysicsMaterialInspectorUiTests
{
    [DesktopFact]
    public void Selecting_the_asset_shows_the_five_fields()
    {
        using var folder = TempFolder.Create();
        var asset = Path.Combine(folder.Path, "shared.physicMaterial");
        File.Copy(Path.Combine(BuildOutput.RepositoryRoot, "Tests", "Data", "PhysicsMaterial", "shared.physicMaterial"), asset);

        using var app = EditorApp.LaunchWithAsset(asset);

        Assert.NotNull(app.WaitForElementAnywhere("Inspector.PhysicsMaterial.DynamicFriction", TimeSpan.FromSeconds(15)));
        var tops = new[] { "DynamicFriction", "StaticFriction", "Bounciness", "FrictionCombine", "BounceCombine" }
            .Select(name => app.FindElementAnywhere("Inspector.PhysicsMaterial." + name))
            .ToList();
        Assert.All(tops, Assert.NotNull);
        var ys = tops.Select(element => element!.BoundingRectangle.Top).ToList();
        Assert.Equal(ys.Order(), ys);
        Assert.Equal(5, ys.Distinct().Count());
        app.CloseNormally();
    }
}
