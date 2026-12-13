using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using AvalonDock;
using AvalonDock.Layout;
using AvalonDock.Themes.VS2013.Themes;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Shell;

/// <summary>パネルの見出しのつまみを消し、選択中のタブを上の線と背景で見分けられるようにする。</summary>
[Collection(PlayTintBrushTests.AvalonDockThemeCollection)]
public sealed class PanelTabStyleTests
{
    [Theory]
    [InlineData("ToolWindowCaptionActiveGrip")]
    [InlineData("ToolWindowCaptionInactiveGrip")]
    public void CaptionGripIsTransparent(string dockKey) => StaTest.Run(() =>
    {
        using var host = MainWindowTestHost.Show();
        var manager = host.FindByAutomationId<DockingManager>("DockManager");
        var resolved = manager.TryFindResource(new ComponentResourceKey(typeof(ResourceKeys), dockKey));
        var brush = Assert.IsType<SolidColorBrush>(resolved);
        Assert.Equal(Colors.Transparent, brush.Color);
    });

    [Fact]
    public void SelectedTabHasTopAccentLine() => StaTest.Run(() =>
    {
        using var host = MainWindowTestHost.Show();
        // 既定のレイアウトで複数のタブを持つのは、Project と Console と Rendering Debugger の領域。
        var tabs = host.FindAll<TabItem>(t => t.DataContext is LayoutAnchorable { ContentId: "Project" or "Console" or "RenderingDebugger" });
        Assert.True(tabs.Count >= 2, $"下の領域のタブが {tabs.Count} 個しか無い");
        var selected = Assert.Single(tabs, t => t.IsSelected);
        var unselected = tabs.Where(t => !t.IsSelected).ToList();
        Assert.NotEmpty(unselected);

        var panel = BrushColor(host, "PanelBackgroundBrush");
        var strip = BrushColor(host, "TabStripBackgroundBrush");
        var accent = BrushColor(host, "SelectionBackgroundBrush");

        Assert.Equal(panel, Assert.IsType<SolidColorBrush>(selected.Background).Color);
        var selectedLine = TopLine(selected);
        Assert.Equal(accent, Assert.IsType<SolidColorBrush>(selectedLine.BorderBrush).Color);
        Assert.Equal(new Thickness(0, 2, 0, 0), selectedLine.BorderThickness);

        foreach (var tab in unselected)
        {
            Assert.Equal(strip, Assert.IsType<SolidColorBrush>(tab.Background).Color);
            Assert.Equal(0, TopLine(tab).BorderThickness.Top);
        }

        foreach (var tab in tabs)
        {
            Assert.Equal(28, tab.ActualHeight);
            Assert.Equal(new Thickness(12, 0, 12, 0), tab.Padding);
        }
    });

    private static Color BrushColor(MainWindowTestHost host, string key) =>
        Assert.IsType<SolidColorBrush>(host.Window.FindResource(key)).Color;

    private static Border TopLine(TabItem tab)
    {
        var line = tab.Template.FindName("TopLine", tab) as Border;
        Assert.True(line is not null, "タブのテンプレートに上の線（TopLine）が無い");
        return line!;
    }
}
