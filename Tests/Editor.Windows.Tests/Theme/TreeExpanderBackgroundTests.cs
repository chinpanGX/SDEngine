using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Media;
using System.Windows.Shapes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Hierarchy;
using SDEngine.Editor.Project;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Theme;

/// <summary>
/// 実際の Hierarchy パネルと Project パネル（フォルダツリー）の、子のある行の開閉の矢印は、背景が透明に解決される（白い四角にならない）。
/// 画素は見ず、WPF の部品のブラシを調べる。ホバーと押下は本物のマウスを使わず、トリガの Setter を読む。
/// </summary>
public sealed class TreeExpanderBackgroundTests
{
    private const double MinContrast = 4.5;

    [Theory]
    [InlineData("Hierarchy")]
    [InlineData("Project")]
    public void ExpanderBackgroundIsTransparent(string panel) => StaTest.Run(() =>
    {
        var resources = ThemeInputPartsTests.EnsureThemedApplication();
        FrameworkElement view = panel == "Hierarchy" ? HierarchyWithChild() : new ProjectPanel();
        // テーマの縦の補助線のブラシは凍結できず、最初に使ったスレッドのものになる。テストはスレッドを分けるので、矢印に関係しないこのブラシだけ、パネルの辞書で差し替える。
        view.Resources["TreeGuideBrush"] = Brushes.Transparent;
        ThemeInputPartsTests.Host(view, _ =>
        {
            var (expander, list, rowTriggers) = panel == "Hierarchy" ? HierarchyExpander(view) : ProjectExpander(view);
            Assert.True(expander.IsVisible, "子のある行の矢印が見えていない");
            Assert.Same(resources["TreeExpanderToggle"], expander.Style);

            // 閉じた状態と開いた状態。部品の値と、テンプレートの中で実際に塗る Border の両方を見る。
            foreach (var expanded in new[] { false, true })
            {
                expander.IsChecked = expanded;
                expander.UpdateLayout();
                AssertTransparent(expander.Background, $"矢印（開いた = {expanded}）");
                AssertTransparent(ThemeInputPartsTests.FindFirst<Border>(expander, _ => true).Background, $"矢印の中の Border（開いた = {expanded}）");
            }

            // ホバー、押下、開閉のどのトリガも、矢印の背景を塗らない（行のトリガが矢印を名指しで塗る場合も含む）。
            AssertNoOpaqueBackgroundSetter(expander.Template.Triggers, null);
            AssertNoOpaqueBackgroundSetter(expander.Style.Triggers, null);
            AssertNoOpaqueBackgroundSetter(rowTriggers, expander.Name);

            // 矢印は字の色。透けて見える背景（一覧の背景、選択、ホバー）のどれとも読み分けられる。
            var glyph = Assert.IsType<SolidColorBrush>(ThemeInputPartsTests.TemplatePart<Path>(expander, "Glyph").Fill).Color;
            Assert.Equal(Assert.IsType<SolidColorBrush>(resources["TextColorBrush"]).Color, glyph);
            var below = new[]
            {
                Assert.IsType<SolidColorBrush>(list.Background).Color,
                (Color)resources["SelectionBackground"],
                (Color)resources["HoverBackground"],
            };
            foreach (var back in below)
            {
                Assert.Equal(byte.MaxValue, back.A);
                var ratio = ThemeInputPartsTests.Ratio(glyph, back);
                Assert.True(ratio >= MinContrast, $"矢印 {glyph} と背景 {back} のコントラストが足りない: {ratio:0.00}");
            }
        });
    });

    /// <summary>子を 1 つ持つエンティティが 1 つあるシーンにつないだ Hierarchy パネル。</summary>
    private static HierarchyPanel HierarchyWithChild()
    {
        var document = new SceneDocument();
        var parent = EntityId.NewId();
        document.CreateEntity(parent, null, 0, []);
        document.CreateEntity(EntityId.NewId(), parent, 0, []);
        var hierarchy = new HierarchyViewModel(document, new SelectionService());
        return new HierarchyPanel { DataContext = new HierarchyPanelViewModel(hierarchy) };
    }

    /// <summary>Hierarchy の矢印は、一覧の行のテンプレートの中にある。子のある最初の行のものを返す。</summary>
    private static (ToggleButton Expander, Control List, TriggerCollection RowTriggers) HierarchyExpander(FrameworkElement view)
    {
        var rows = (ListBox)view.FindName("RowList");
        rows.UpdateLayout();
        var expander = ThemeInputPartsTests.FindFirst<ToggleButton>(rows,
            toggle => toggle.Name == "Expander" && toggle.DataContext is HierarchyRowViewModel { HasChildren: true });
        return (expander, rows, rows.ItemTemplate.Triggers);
    }

    /// <summary>Project の矢印は、木の項目のテンプレートの中にある。子を 1 つ持つ項目を足して、その矢印を返す。</summary>
    private static (ToggleButton Expander, Control List, TriggerCollection RowTriggers) ProjectExpander(FrameworkElement view)
    {
        var tree = ThemeInputPartsTests.FindFirst<TreeView>(view, _ => true);
        var item = new TreeViewItem { Header = "Assets" };
        item.Items.Add("Textures");
        tree.Items.Add(item);
        tree.UpdateLayout();
        return (ThemeInputPartsTests.TemplatePart<ToggleButton>(item, "Expander"), tree, item.Template.Triggers);
    }

    private static void AssertTransparent(Brush? brush, string what)
    {
        var solid = Assert.IsType<SolidColorBrush>(brush);
        Assert.True(solid.Color.A == 0, $"{what} の背景が透明でない: {solid.Color}");
    }

    /// <summary>トリガの Setter に、背景を透明でない色にするものが無い。targetName を渡すと、その名前の部品に向けた Setter だけを見る。</summary>
    private static void AssertNoOpaqueBackgroundSetter(TriggerCollection triggers, string? targetName)
    {
        var setters = triggers.SelectMany(trigger => trigger switch
        {
            Trigger single => single.Setters,
            MultiTrigger multi => multi.Setters,
            DataTrigger data => data.Setters,
            MultiDataTrigger multiData => multiData.Setters,
            _ => [],
        }).OfType<Setter>();
        foreach (var setter in setters)
        {
            // Control、Border、Panel の Background は、同じ依存関係プロパティ。
            if (setter.Property == Control.BackgroundProperty && (targetName is null || setter.TargetName == targetName))
            {
                Assert.True(setter.Value is SolidColorBrush { Color.A: 0 }, $"トリガが矢印の背景を塗る: {setter.Value}");
            }
        }
    }
}
