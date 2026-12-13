using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Media;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Shell;

/// <summary>ステータスバーの背景が BorderColorBrush で、各項目がテーマの色の枠に入り、列が変わらない。</summary>
[Collection(PlayTintBrushTests.AvalonDockThemeCollection)]
public sealed class StatusBarChipTests
{
    [Theory]
    [InlineData("Status.LatestLog", 0)]
    [InlineData("Status.Connection", 1)]
    [InlineData("Status.Gpu", 2)]
    [InlineData("Status.DebugLayer", 2)]
    public void ItemIsInThemedChip(string automationId, int column) => StaTest.Run(() =>
    {
        using var host = MainWindowTestHost.Show();
        var bar = host.FindByAutomationId<StatusBar>("MainStatusBar");
        var borderColor = ((SolidColorBrush)host.Window.FindResource("BorderColorBrush")).Color;
        Assert.Equal(borderColor, Assert.IsType<SolidColorBrush>(bar.Background).Color);

        var item = host.FindByAutomationId<FrameworkElement>(automationId);
        var chip = FindChip(item, bar);
        Assert.NotNull(chip);
        var menuColor = ((SolidColorBrush)host.Window.FindResource("MenuBackgroundBrush")).Color;
        Assert.Equal(menuColor, Assert.IsType<SolidColorBrush>(chip.Background).Color);
        Assert.Equal(new CornerRadius(2), chip.CornerRadius);

        Assert.Equal(column, Grid.GetColumn(FindGridChild(item, bar)));
    });

    [Fact]
    public void GpuAndCpuShareOneChip() => StaTest.Run(() =>
    {
        using var host = MainWindowTestHost.Show();
        var bar = host.FindByAutomationId<StatusBar>("MainStatusBar");
        var gpu = FindChip(host.FindByAutomationId<FrameworkElement>("Status.Gpu"), bar);
        var cpu = FindChip(host.FindByAutomationId<FrameworkElement>("Status.Cpu"), bar);
        Assert.NotNull(gpu);
        Assert.Same(gpu, cpu);
    });

    // 項目から StatusBarItem の手前まで登り、背景の色を持つ最初の Border を枠とみなす（StatusBarItem のテンプレートの Border は数えない）
    private static Border? FindChip(DependencyObject start, StatusBar bar)
    {
        for (var e = VisualTreeHelper.GetParent(start); e is not null && e is not StatusBarItem && !ReferenceEquals(e, bar); e = VisualTreeHelper.GetParent(e))
        {
            if (e is Border { Background: SolidColorBrush { Color.A: > 0 } } border)
            {
                return border;
            }
        }
        return null;
    }

    // ステータスバーの列の Grid の直下にある祖先（列が付く要素）
    private static UIElement FindGridChild(DependencyObject start, StatusBar bar)
    {
        var e = start;
        while (VisualTreeHelper.GetParent(e) is { } parent && !ReferenceEquals(parent, bar))
        {
            if (parent is Grid grid && grid.IsItemsHost)
            {
                return (UIElement)e;
            }
            e = parent;
        }
        throw new InvalidOperationException("ステータスバーの列の Grid が見つからない");
    }
}
