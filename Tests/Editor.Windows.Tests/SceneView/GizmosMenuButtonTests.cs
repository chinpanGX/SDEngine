using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using SDEngine.Editor.SceneView;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.SceneView;

/// <summary>
/// Scene View のツールバーの Gizmos メニューが、文字でなくアイコンのボタンで、ツールチップと名前が「Gizmos」、子の項目は変わらない。
/// 画素は見ず、テストのプロセスの中で WPF の部品を調べる。
/// </summary>
public sealed class GizmosMenuButtonTests
{
    [Fact]
    public void GizmosMenuIsIconButtonWithSameItems() => StaTest.Run(() =>
    {
        ThemeInputPartsTests.EnsureThemedApplication();
        // DataContext が無くても、結び付けの失敗は表示だけで例外にならない
        var toolbar = new SceneViewToolbar();
        ThemeInputPartsTests.Host(toolbar, _ =>
        {
            var menu = FindByAutomationId(toolbar, "SceneViewGizmosMenu");
            Assert.NotNull(menu);

            // (1) 見出しに「Gizmos v」が無く、アイコンのフォントが Material Symbols Outlined
            var texts = TextsOf(menu.Header).ToList();
            Assert.DoesNotContain(texts, text => text.Text.Contains("Gizmos v", StringComparison.Ordinal));
            Assert.Contains(texts, text => text.FontFamily.Source.Contains("Material Symbols Outlined", StringComparison.Ordinal));

            // (2) ツールチップと名前
            Assert.Equal("Gizmos", menu.ToolTip);
            Assert.Equal("Gizmos", AutomationProperties.GetName(menu));

            // (3) 子の項目と順
            var headers = menu.Items.OfType<MenuItem>().Select(item => Convert.ToString(item.Header) ?? "").ToArray();
            Assert.Equal(["Grid", "Icons", "Volume"], headers);
        });
    });

    private static MenuItem? FindByAutomationId(DependencyObject root, string id)
    {
        foreach (var child in LogicalTreeHelper.GetChildren(root).OfType<DependencyObject>())
        {
            if (child is MenuItem item && AutomationProperties.GetAutomationId(item) == id)
            {
                return item;
            }
            if (FindByAutomationId(child, id) is { } nested)
            {
                return nested;
            }
        }
        return null;
    }

    /// <summary>見出しの中の TextBlock。見出しが文字だけなら、その文字を持つ TextBlock として返す。</summary>
    private static IEnumerable<TextBlock> TextsOf(object header)
    {
        if (header is string text)
        {
            yield return new TextBlock { Text = text };
            yield break;
        }
        if (header is not DependencyObject root)
        {
            yield break;
        }
        if (root is TextBlock block)
        {
            yield return block;
        }
        foreach (var child in LogicalTreeHelper.GetChildren(root).OfType<DependencyObject>())
        {
            foreach (var nested in TextsOf(child))
            {
                yield return nested;
            }
        }
    }
}
