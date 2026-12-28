using System.IO;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Inspector;
using SDEngine.Editor.UiTests;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Inspector;

/// <summary>書き出すシーンの一覧を選ぶと、Inspector に行が出る。</summary>
public sealed class EditorBuildSettingsInspectorViewTests
{
    private const string Prefix = "Inspector.EditorBuildSettings.Row.";

    [Fact]
    public void RowsShowMissingAndToggle() => StaTest.Run(() =>
    {
        ThemeInputPartsTests.EnsureThemedApplication();
        using var folder = TempFolder.Create();
        Directory.CreateDirectory(Path.Combine(folder.Path, "Assets"));
        File.WriteAllText(Path.Combine(folder.Path, "Assets", "A.scene"), "x");
        var database = new AssetDatabase(folder.Path);
        database.Refresh();
        Assert.True(database.TryGetGuid("Assets/A.scene", out var guid));
        var document = new EditorBuildSettingsDocument(
            EditorBuildSettingsSerializer.AssetPath,
            [new(true, "Assets/A.scene", guid), new(true, "Assets/Gone.scene", AssetGuid.NewId())], database);
        var schema = SchemaDocument.Load(Path.Combine(AppContext.BaseDirectory, "schema.json"), null);
        var selection = new AssetSelectionService();
        using var inspector = new InspectorViewModel(
            new SceneDocument(), new SelectionService(), new UndoStack(), schema,
            assets: new AssetReferenceCatalog(database, new PhysicalAssetFileSystem(folder.Path)), assetSelection: selection,
            editorBuildSettingsOpener: _ => document);
        selection.Select(EditorBuildSettingsSerializer.AssetPath);
        var panel = new InspectorPanel { DataContext = new InspectorPanelViewModel(inspector) };

        ThemeInputPartsTests.Host(panel, window =>
        {
            T Find<T>(string id) where T : FrameworkElement =>
                Descendants<T>(panel).Single(element => AutomationProperties.GetAutomationId(element) == Prefix + id);

            Assert.False(Find<TextBlock>("0.Missing").IsVisible);
            Assert.True(Find<TextBlock>("1.Missing").IsVisible);
            Assert.Equal("Missing", Find<TextBlock>("1.Missing").Text);
            Assert.Equal("Assets/A.scene", Find<TextBlock>("0.Path").Text);
            Assert.Equal("0", Find<TextBlock>("0.Index").Text);

            Find<CheckBox>("0.Enabled").IsChecked = false;
            window.UpdateLayout();
            Assert.False(document.Scenes[0].Enabled);
            Assert.Equal(string.Empty, Find<TextBlock>("0.Index").Text);
            Assert.Equal("0", Find<TextBlock>("1.Index").Text);
        });
    });

    private static IEnumerable<T> Descendants<T>(DependencyObject root) where T : DependencyObject
    {
        for (var index = 0; index < VisualTreeHelper.GetChildrenCount(root); index++)
        {
            var child = VisualTreeHelper.GetChild(root, index);
            if (child is T match)
            {
                yield return match;
            }
            foreach (var inner in Descendants<T>(child))
            {
                yield return inner;
            }
        }
    }
}
