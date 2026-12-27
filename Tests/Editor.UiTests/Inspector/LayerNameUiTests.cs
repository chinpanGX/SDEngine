using FlaUI.Core.AutomationElements;
using FlaUI.Core.Definitions;
using Xunit;

namespace SDEngine.Editor.UiTests;

// 物理の設定で名前を付けたレイヤーを、Inspector のヘッダで選んで保存できる。
public class LayerNameUiTests
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(15);

    [DesktopFact]
    public void A_named_layer_can_be_chosen_in_the_header()
    {
        using var folder = TempFolder.Create();
        var project = Path.Combine(folder.Path, "project");
        var scene = Path.Combine(project, "Assets", "Scenes", "inspector_basic.scene");
        CopyFromRepository(Path.Combine("Tests", "Data", "PhysicsManager", "known.asset"), Path.Combine(project, "Assets", "Settings", "PhysicsManager.asset"));
        CopyFromRepository(Path.Combine("Tests", "Scenes", "inspector_basic.scene"), scene);

        using var app = EditorApp.LaunchProject(
            Path.Combine(folder.Path, "settings"), project, "--no-spawn", "--test-scene", scene, "--select", "Cube");
        var layer = app.WaitForElementAnywhere("Inspector_Layer", s_wait);
        Assert.NotNull(layer);

        layer.Patterns.ExpandCollapse.Pattern.Expand();
        AutomationElement[] items = [];
        Assert.True(SpinWait.SpinUntil(() => (items = Items(layer)).Length > 0, s_wait), "Layer の一覧が開かない");
        Assert.Equal(["Default", "TransparentFX", "Ignore Raycast", "Water", "UI", "Player", "Bullet"], items.Select(item => item.Name));
        items.Single(item => item.Name == "Player").Patterns.SelectionItem.Pattern.Select();
        layer.Patterns.ExpandCollapse.Pattern.Collapse();
        Assert.Equal("Player", Assert.Single(layer.Patterns.Selection.Pattern.Selection.Value).Name);

        app.WaitForElementAnywhere("Menu.File", s_wait)!.AsMenuItem().Expand();
        app.WaitForElementAnywhere("Menu.Save", s_wait)!.AsMenuItem().Invoke();
        Assert.True(SpinWait.SpinUntil(() => CubeLayer(scene) == "m_Layer: 8", s_wait), $"保存した Cube の Layer が違う: {CubeLayer(scene)}");
        app.CloseNormally();
    }

    private static AutomationElement[] Items(AutomationElement comboBox)
    {
        return comboBox.FindAllDescendants(cf => cf.ByControlType(ControlType.ListItem));
    }

    private static string CubeLayer(string scene)
    {
        try
        {
            return File.ReadLines(scene)
                .SkipWhile(line => line.Trim() is not ("m_Name: \"Cube\"" or "m_Name: Cube"))
                .First(line => line.TrimStart().StartsWith("m_Layer:", StringComparison.Ordinal)).Trim();
        }
        catch (Exception exception) when (exception is IOException or InvalidOperationException)
        {
            // 保存の途中。
            return "";
        }
    }

    private static void CopyFromRepository(string source, string target)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(target)!);
        File.Copy(Path.Combine(BuildOutput.RepositoryRoot, source), target);
    }
}
