using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.ProjectSettings;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Inspector;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Inspector;

/// <summary>会社名、製品名、版の設定を選ぶと、3 つの欄と注意の文が出る。</summary>
public sealed class ProjectSettingsInspectorViewTests
{
    private const string Prefix = "Inspector.ProjectSettings.";

    [Fact]
    public void View_BindsTheThreeFieldsAndTheNotice() => StaTest.Run(() =>
    {
        const string AssetPath = "Assets/Settings/ProjectSettings.asset";
        ThemeInputPartsTests.EnsureThemedApplication();
        var schema = SchemaDocument.Load(System.IO.Path.Combine(AppContext.BaseDirectory, "schema.json"), null);
        var document = new ProjectSettingsDocument(AssetPath);
        var undo = new UndoStack();
        var selection = new AssetSelectionService();
        using var inspector = new InspectorViewModel(
            new SceneDocument(), new SelectionService(), undo, schema, assetSelection: selection,
            projectSettingsOpener: _ => new ProjectSettingsInspectorViewModel(document, undo, "C:/Work/MyGame"));
        selection.Select(AssetPath);
        var panel = new InspectorPanel { DataContext = new InspectorPanelViewModel(inspector) };

        ThemeInputPartsTests.Host(panel, window =>
        {
            T Find<T>(string id) where T : FrameworkElement =>
                Descendants<T>(panel).Single(element => AutomationProperties.GetAutomationId(element) == Prefix + id);
            void Enter(string id, string text)
            {
                var box = Find<TextBox>(id);
                box.Text = text;
                box.GetBindingExpression(TextBox.TextProperty).UpdateSource();
            }

            Assert.Equal("DefaultCompany", Find<TextBox>("CompanyName").Text);
            Assert.Equal("MyGame", Find<TextBox>("ProductName").Text);
            Assert.Equal("0.1.0", Find<TextBox>("Version").Text);

            Enter("CompanyName", "会社");
            Enter("ProductName", "ゲーム");
            Enter("Version", "1.2.3");
            window.UpdateLayout();

            Assert.Equal(new ProjectSettings { CompanyName = "会社", ProductName = "ゲーム", Version = "1.2.3" }, document.Settings);
            Assert.Equal("ProjectSettings*", Find<TextBlock>("Title").Text);
            var notice = Find<TextBlock>("Notice");
            Assert.Contains("前のデータは読まれません", notice.Text);
            Assert.True(notice.IsVisible);
            Assert.True(notice.ActualHeight > 0);

            // 空にした欄には、書いた既定の値が出る。
            Enter("ProductName", "");
            Assert.Equal("MyGame", Find<TextBox>("ProductName").Text);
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
