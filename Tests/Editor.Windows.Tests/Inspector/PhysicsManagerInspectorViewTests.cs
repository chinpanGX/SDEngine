using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Inspector;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Inspector;

/// <summary>物理の設定を選ぶと、当たるレイヤーの組の三角形の表が、見出しとそろって出る。</summary>
public sealed class PhysicsManagerInspectorViewTests
{
    private const string MatrixPrefix = "Inspector.PhysicsManager.Matrix.";
    private const string RowPrefix = MatrixPrefix + "Row.";
    private const string ColumnPrefix = MatrixPrefix + "Column.";

    [Fact]
    public void MatrixShowsACheckBoxPerPair() => StaTest.Run(() =>
    {
        ThemeInputPartsTests.EnsureThemedApplication();
        var schema = SchemaDocument.Load(System.IO.Path.Combine(AppContext.BaseDirectory, "schema.json"), null);
        var document = new PhysicsManagerAssetDocument("Assets/Settings/PhysicsManager.asset");
        var selection = new AssetSelectionService();
        using var inspector = new InspectorViewModel(
            new SceneDocument(), new SelectionService(), new UndoStack(), schema, assetSelection: selection,
            physicsManagerOpener: _ => document);
        selection.Select("Assets/Settings/PhysicsManager.asset");
        var panel = new InspectorPanel { DataContext = new InspectorPanelViewModel(inspector) };

        ThemeInputPartsTests.Host(panel, window =>
        {
            Rect Bounds(FrameworkElement element) =>
                element.TransformToAncestor(window).TransformBounds(new Rect(element.RenderSize));
            static double CenterX(Rect rect) => rect.X + (rect.Width / 2);
            static double CenterY(Rect rect) => rect.Y + (rect.Height / 2);
            Dictionary<string, TextBlock> Headers(string prefix) => Descendants<TextBlock>(panel)
                .Where(text => AutomationProperties.GetAutomationId(text).StartsWith(prefix, StringComparison.Ordinal))
                .ToDictionary(text => AutomationProperties.GetAutomationId(text)[prefix.Length..]);

            var checks = Descendants<CheckBox>(panel)
                .Where(box => AutomationProperties.GetAutomationId(box).StartsWith(MatrixPrefix, StringComparison.Ordinal))
                .ToDictionary(box => AutomationProperties.GetAutomationId(box)[MatrixPrefix.Length..]);
            Assert.Equal(15, checks.Count);

            var rows = Headers(RowPrefix);
            var columns = Headers(ColumnPrefix);
            Assert.Equal(["Default", "TransparentFX", "Ignore Raycast", "Water", "UI"],
                rows.Values.OrderBy(text => Bounds(text).Y).Select(text => text.Text));
            Assert.Equal(["UI", "Water", "Ignore Raycast", "TransparentFX", "Default"],
                columns.Values.OrderBy(text => Bounds(text).X).Select(text => text.Text));
            foreach (var (id, box) in checks)
            {
                var pair = id.Split('.');
                Assert.InRange(CenterY(Bounds(box)) - CenterY(Bounds(rows[pair[0]])), -5, 5);
                Assert.InRange(CenterX(Bounds(box)) - CenterX(Bounds(columns[pair[1]])), -5, 5);
            }
            // 列の見出しは、縦に読む向き。
            Assert.True(Bounds(columns["2"]).Height > Bounds(columns["2"]).Width);

            checks["0.4"].IsChecked = false;
            Assert.False(document.Settings.CanLayersCollide(0, 4));
        });
    });

    [Fact]
    public void LayerNameFieldsEditTheDocument() => StaTest.Run(() =>
    {
        const string LayerPrefix = "Inspector.PhysicsManager.Layer.";
        ThemeInputPartsTests.EnsureThemedApplication();
        var schema = SchemaDocument.Load(System.IO.Path.Combine(AppContext.BaseDirectory, "schema.json"), null);
        var document = new PhysicsManagerAssetDocument("Assets/Settings/PhysicsManager.asset");
        var selection = new AssetSelectionService();
        using var inspector = new InspectorViewModel(
            new SceneDocument(), new SelectionService(), new UndoStack(), schema, assetSelection: selection,
            physicsManagerOpener: _ => document);
        selection.Select("Assets/Settings/PhysicsManager.asset");
        var panel = new InspectorPanel { DataContext = new InspectorPanelViewModel(inspector) };

        ThemeInputPartsTests.Host(panel, window =>
        {
            string HeaderText(string id) =>
                Descendants<TextBlock>(panel).Single(text => AutomationProperties.GetAutomationId(text) == id).Text;
            string LabelOf(TextBox box) => ((Grid)box.Parent).Children.OfType<TextBlock>().Single().Text;

            var boxes = Descendants<TextBox>(panel)
                .Where(box => AutomationProperties.GetAutomationId(box).StartsWith(LayerPrefix, StringComparison.Ordinal))
                .OrderBy(box => box.TransformToAncestor(window).Transform(default).Y)
                .ToList();
            Assert.Equal(Enumerable.Range(0, 32).Select(index => LayerPrefix + index), boxes.Select(AutomationProperties.GetAutomationId));
            Assert.Equal([0, 1, 2, 4, 5], Enumerable.Range(0, 32).Where(index => boxes[index].IsReadOnly));
            Assert.Equal(["Default", "TransparentFX", "Ignore Raycast", "Water", "UI"], boxes.Where(box => box.IsReadOnly).Select(box => box.Text));
            Assert.Equal("Builtin Layer 0", LabelOf(boxes[0]));
            Assert.Equal("User Layer 6", LabelOf(boxes[6]));

            boxes[6].Text = "Player";
            boxes[6].GetBindingExpression(TextBox.TextProperty).UpdateSource();
            window.UpdateLayout();

            Assert.Equal("Player", document.Settings.LayerNames[6]);
            Assert.Equal("Player", HeaderText(RowPrefix + "6"));
            Assert.Equal("Player", HeaderText(ColumnPrefix + "6"));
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
