using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Shell;

/// <summary>メインのツールバーで、再生のグループが中央にあり、グループの間がテーマの色の区切りで分かれる。</summary>
[Collection(PlayTintBrushTests.AvalonDockThemeCollection)]
public sealed class MainToolbarLayoutTests
{
    [Theory]
    [InlineData(1280)]
    [InlineData(1920)]
    public void PlaybackGroupIsCenteredAndGroupsAreDivided(double width) => StaTest.Run(() =>
    {
        using var host = MainWindowTestHost.Show(width);
        var bar = host.FindByAutomationId<FrameworkElement>("MainToolbar");
        double Left(string id) => host.FindByAutomationId<FrameworkElement>(id).TranslatePoint(new Point(0, 0), bar).X;

        // 再生の範囲の中心とツールバーの中心の差が 2px 以内
        var step = host.FindByAutomationId<FrameworkElement>("Playback.Step");
        var groupCenter = (Left("Playback.Play") + Left("Playback.Step") + step.ActualWidth) / 2;
        Assert.InRange(groupCenter - bar.ActualWidth / 2, -2.0, 2.0);

        // 区切りが 3 つ、背景が BorderColorBrush、幅 1、高さ 18
        var dividerStyle = (Style)host.Window.FindResource("ToolbarDivider");
        var dividers = host.FindAll<Border>(b => ReferenceEquals(b.Style, dividerStyle));
        Assert.Equal(3, dividers.Count);
        var borderColor = ((SolidColorBrush)host.Window.FindResource("BorderColorBrush")).Color;
        foreach (var divider in dividers)
        {
            Assert.Equal(borderColor, Assert.IsType<SolidColorBrush>(divider.Background).Color);
            Assert.Equal(1.0, divider.ActualWidth);
            Assert.Equal(18.0, divider.ActualHeight);
        }

        // 区切りの場所: Tool と Pivot の間、Space と再生の間、再生と Time Scale の間
        var dividerXs = dividers.Select(d => d.TranslatePoint(new Point(0, 0), bar).X).Order().ToArray();
        Assert.InRange(dividerXs[0], Left("Tool.Scale"), Left("Pivot.Pivot"));
        Assert.InRange(dividerXs[1], Left("Space.Local"), Left("Playback.Play"));
        Assert.InRange(dividerXs[2], Left("Playback.Step"), Left("Playback.TimeScale"));

        // Tool、Pivot、Space、再生、Time Scale の順に左から右へ並ぶ
        string[] order = ["Tool.Hand", "Tool.Scale", "Pivot.Pivot", "Pivot.Center", "Space.Global", "Space.Local",
            "Playback.Play", "Playback.Pause", "Playback.Step", "Playback.TimeScale"];
        var xs = order.Select(Left).ToArray();
        for (var i = 1; i < xs.Length; i++)
        {
            Assert.True(xs[i - 1] < xs[i], $"{order[i - 1]} ({xs[i - 1]}) が {order[i]} ({xs[i]}) より左に無い");
        }
    });
}
