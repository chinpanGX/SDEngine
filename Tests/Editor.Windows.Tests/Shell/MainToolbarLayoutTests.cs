using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using SDEngine.Editor.Core.Shell;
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
        var dividerStyle = (Style)bar.FindResource("ToolbarDivider");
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

    // WPF は、結び付けの誤りで例外を出さない。ボタンごとに、Command と選択の色が本物の ViewModel につながっていることを確かめる。
    [Fact]
    public void ToolbarControlsAreBoundToTheViewModel() => StaTest.Run(() =>
    {
        using var host = MainWindowTestHost.Show();
        var toolbar = Assert.IsType<MainWindowViewModel>(host.Window.DataContext).Toolbar;

        // 組の中で、今と違う値から順に選ぶ。既定の Move、Pivot、Global は、ほかを選んだあとに選び直す。
        string[] radios = ["Tool.Hand", "Tool.Move", "Tool.Rotate", "Tool.Scale",
            "Pivot.Center", "Pivot.Pivot", "Space.Local", "Space.Global"];
        foreach (var id in radios)
        {
            var radio = host.FindByAutomationId<RadioButton>(id);
            Assert.True(radio.Command is not null, $"{id} の Command が無い");
            Assert.False(radio.IsChecked, $"{id} が、選ぶ前から選択の色になっている");
            radio.Command.Execute(radio.CommandParameter);
            Assert.True(radio.IsChecked, $"{id} を選んでも、選択の色にならない");
        }

        Assert.Same(toolbar.Playback.PlayCommand, host.FindByAutomationId<Button>("Playback.Play").Command);
        Assert.Same(toolbar.Playback.PauseCommand, host.FindByAutomationId<Button>("Playback.Pause").Command);
        Assert.Same(toolbar.Playback.StepCommand, host.FindByAutomationId<Button>("Playback.Step").Command);

        var timeScale = host.FindByAutomationId<TextBox>("Playback.TimeScale");
        Assert.Equal("1", timeScale.Text);
        timeScale.Text = "2.5";
        timeScale.GetBindingExpression(TextBox.TextProperty)!.UpdateSource();
        Assert.Equal(2.5, toolbar.Playback.TimeScale);
    });
}
