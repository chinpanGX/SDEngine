using System.IO;
using System.Windows;
using System.Windows.Controls;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Project;
using SDEngine.Editor.UiTests;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Project;

/// <summary>Project の 2 つの Create のメニュー（<c>+ Create</c> と右クリック）が、Assets メニューの Create と同じ項目を持つ。</summary>
public sealed class ProjectCreateMenuTests
{
    private const string VariantHeader = "Prefab Variant";

    [Fact]
    public void BothCreateMenusMatchAllItems() => StaTest.Run(() =>
    {
        ThemeBrushTests.EnsureApplication();
        var expected = CreateAssetViewModel.AllItems.Select(item => (item.Group, item.Header, Tag: (string?)item.Kind.ToString())).ToList();
        Assert.NotEmpty(expected);
        foreach (var menu in CreateMenus(new ProjectPanel()))
        {
            var leaves = Leaves(menu);
            Assert.Equal(VariantHeader, leaves[^1].Item.Header);
            Assert.Equal(expected, leaves.SkipLast(1).Select(leaf => (leaf.Group, (string)leaf.Item.Header, leaf.Item.Tag as string)));
        }
    });

    [Theory]
    [InlineData(0)]
    [InlineData(1)]
    public void InputManagerItemCreatesTheAsset(int menuIndex) => StaTest.Run(() =>
    {
        ThemeBrushTests.EnsureApplication();
        using var folder = TempFolder.Create();
        Directory.CreateDirectory(Path.Combine(folder.Path, "Assets"));
        var database = new AssetDatabase(folder.Path);
        database.Refresh();
        var project = new ProjectViewModel(new PhysicalAssetFileSystem(folder.Path), ProjectViewModel.DefaultRoot, database);
        var schema = SchemaDocument.Load(Path.Combine(AppContext.BaseDirectory, "schema.json"), null);
        project.CreateAsset = new CreateAssetViewModel(new AssetFactory(database, schema), project, new AssetSelectionService());
        var panel = new ProjectPanel { DataContext = project };

        var item = Leaves(CreateMenus(panel)[menuIndex]).Single(leaf => leaf.Item.Header is "Input Manager").Item;
        item.RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent));

        Assert.True(File.Exists(Path.Combine(folder.Path, "Assets", "Settings", "InputManager.asset")));
    });

    [Theory]
    [InlineData(0)]
    [InlineData(1)]
    public void PhysicsMaterialItemCreatesTheAsset(int menuIndex) => StaTest.Run(() =>
    {
        ThemeBrushTests.EnsureApplication();
        using var folder = TempFolder.Create();
        Directory.CreateDirectory(Path.Combine(folder.Path, "Assets"));
        var database = new AssetDatabase(folder.Path);
        database.Refresh();
        var project = new ProjectViewModel(new PhysicalAssetFileSystem(folder.Path), ProjectViewModel.DefaultRoot, database);
        var schema = SchemaDocument.Load(Path.Combine(AppContext.BaseDirectory, "schema.json"), null);
        project.CreateAsset = new CreateAssetViewModel(new AssetFactory(database, schema), project, new AssetSelectionService());
        var panel = new ProjectPanel { DataContext = project };

        var item = Leaves(CreateMenus(panel)[menuIndex]).Single(leaf => leaf.Item.Header is "Physics Material").Item;
        item.RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent));

        Assert.True(File.Exists(Path.Combine(folder.Path, "Assets", "New Physics Material.physicMaterial")));
    });

    // [0] は + Create の直下、[1] は一覧の右クリック > Create の下。
    private static ItemsControl[] CreateMenus(ProjectPanel panel)
    {
        var button = ((Button)panel.FindName("CreateButton")).ContextMenu;
        var list = ((ListBox)panel.FindName("ItemList")).ContextMenu;
        return [button, list.Items.OfType<MenuItem>().Single(item => item.Header is "Create")];
    }

    private static List<(string? Group, MenuItem Item)> Leaves(ItemsControl menu, string? group = null)
    {
        return menu.Items.OfType<MenuItem>()
            .SelectMany(item => item.Items.Count == 0 ? [(group, item)] : Leaves(item, (string)item.Header))
            .ToList();
    }
}
