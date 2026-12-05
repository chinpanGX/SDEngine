using Xunit;

namespace SDEngine.Editor.Tests.Theme;

/// <summary>テーマの色が Unity 風ダークテーマの色の表と一致する。XAML を XML として読む（WPF は使わない）。</summary>
public sealed class ThemeColorTests
{
    public static TheoryData<string, string> D_EDT_08 => new()
    {
        { "MenuBackground", "#2B2B2B" }, { "TabStripBackground", "#262626" },
        { "PanelBackground", "#383838" }, { "ComponentHeaderBackground", "#3E3E3E" },
        { "InputBackground", "#2A2A2A" }, { "BorderColor", "#1A1A1A" },
        { "TextColor", "#D2D2D2" }, { "SubTextColor", "#A8A8A8" },
        { "SelectionBackground", "#2C5D87" }, { "HoverBackground", "#4A4A4A" },
        // 再生中の色づけ（Playmode tint）。黒、不透明度 20 %。
        { "PlaymodeTint", "#33000000" },
    };

    [Theory]
    [MemberData(nameof(D_EDT_08))]
    public void ThemeColorMatchesTheDecision(string key, string expected)
    {
        var colors = ThemeFile.ReadColors(ThemeFile.DarkThemeXaml);
        Assert.True(colors.ContainsKey(key), $"{key} が DarkTheme.xaml に無い");
        Assert.Equal(expected, colors[key], ignoreCase: true);
    }

    [Fact]
    public void ThemeHasNoColorOutsideTheDecision()
    {
        var colors = ThemeFile.ReadColors(ThemeFile.DarkThemeXaml);
        Assert.Equal(D_EDT_08.Select(row => (string)row[0]!).Order(StringComparer.Ordinal), colors.Keys.Order(StringComparer.Ordinal));
    }

    [Theory]
    [InlineData("TextColor")]
    [InlineData("SubTextColor")]
    public void TextOnPanelHasContrastOfAtLeast4_5(string key)
    {
        var colors = ThemeFile.ReadColors(ThemeFile.DarkThemeXaml);
        Assert.True(Contrast.Ratio(colors[key], colors["PanelBackground"]) >= 4.5);
    }
}
