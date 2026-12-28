using FlaUI.Core.Definitions;
using Xunit;

namespace SDEngine.Editor.UiTests;

// 物理の設定（.asset）を選ぶと、Inspector に設定が出る。本物の Editor.exe を、見本の使い捨てのコピーで --select-asset 起動する。
public class PhysicsManagerInspectorUiTests
{
    [DesktopFact]
    public void Selecting_the_asset_shows_the_physics_settings()
    {
        using var folder = TempFolder.Create();
        var asset = Path.Combine(folder.Path, "PhysicsManager.asset");
        File.Copy(Path.Combine(BuildOutput.RepositoryRoot, "Tests", "Data", "PhysicsManager", "known.asset"), asset);

        using var app = EditorApp.LaunchWithAsset(asset);

        Assert.NotNull(app.WaitForElementAnywhere("Inspector.PhysicsManager.Title", TimeSpan.FromSeconds(15)));
        var check = app.FindElementAnywhere("Inspector.PhysicsManager.Matrix.8.9");
        Assert.NotNull(check);
        Assert.Equal(ToggleState.Off, check.Patterns.Toggle.Pattern.ToggleState.Value);
        app.CloseNormally();
    }
}
