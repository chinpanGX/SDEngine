using System.Windows.Media;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Shell;

/// <summary>メインウィンドウのタイトルバーが、テーマの色で暗い表示になる。DWM の値は読み戻さない。</summary>
[Collection(PlayTintBrushTests.AvalonDockThemeCollection)]
public sealed class MainWindowTitleBarTests
{
    [Fact]
    public void TitleBarIsDarkWithThemeColors() => StaTest.Run(() =>
    {
        using var host = MainWindowTestHost.Show();
        var result = host.Window.TitleBarResult;
        Assert.Equal(0, result.DarkModeHr);
        Assert.Equal(0, result.CaptionColorHr);
        Assert.Equal(0, result.TextColorHr);
        Assert.Equal(ToColorRef((Color)host.Window.FindResource("BorderColor")), result.CaptionColorRef);
        Assert.Equal(ToColorRef((Color)host.Window.FindResource("TextColor")), result.TextColorRef);
    });

    private static uint ToColorRef(Color color) => (uint)(color.R | (color.G << 8) | (color.B << 16));
}
