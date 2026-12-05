using System.Windows;
using System.Windows.Media;
using AvalonDock;
using AvalonDock.Themes.VS2013.Themes;
using SDEngine.Editor.Themes;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Theme;

/// <summary>AvalonDock のテーマの上書きと、同梱したフォントが読めること。</summary>
[Collection(PlayTintBrushTests.AvalonDockThemeCollection)]
public sealed class ThemeDockingAndFontTests
{
    [Fact]
    public void DockingThemeColorsAreOverriddenByTheDarkTheme() => StaTest.Run(() =>
    {
        ThemeBrushTests.EnsureApplication();
        var theme = new ResourceDictionary();
        ThemeResources.Load(theme);
        var manager = new DockingManager();
        ThemeResources.ApplyTo(manager);

        AssertDockBrush(manager, "TabBackground", theme, "TabStripBackground");
        AssertDockBrush(manager, "ToolWindowTabSelectedActiveBackground", theme, "PanelBackground");
        AssertDockBrush(manager, "ToolWindowCaptionActiveBackground", theme, "ComponentHeaderBackground");
        AssertDockBrush(manager, "PanelBorderBrush", theme, "BorderColor");
        AssertDockBrush(manager, "ToolWindowTabUnselectedHoveredBackground", theme, "HoverBackground");
    });

    [Fact]
    public void ApplyingTheDockingThemeTwiceKeepsOneOverride() => StaTest.Run(() =>
    {
        ThemeBrushTests.EnsureApplication();
        var manager = new DockingManager();
        ThemeResources.ApplyTo(manager);
        var count = manager.Resources.MergedDictionaries.Count;
        ThemeResources.ApplyTo(manager);
        Assert.Equal(count, manager.Resources.MergedDictionaries.Count);
    });

    [Theory]
    [InlineData("Noto Sans JP", 'A')]
    [InlineData("Noto Sans JP", 'あ')]
    public void BundledFontHasTheGlyph(string family, char sample) => StaTest.Run(() =>
    {
        ThemeBrushTests.EnsureApplication();
        var fonts = Fonts.GetFontFamilies(new Uri("pack://application:,,,/Editor;component/Fonts/"));
        var found = fonts.FirstOrDefault(f => f.Source.EndsWith("#" + family, StringComparison.Ordinal));
        Assert.NotNull(found);
        Assert.True(found.GetTypefaces().First().TryGetGlyphTypeface(out var glyphs));
        Assert.True(glyphs.CharacterToGlyphMap.ContainsKey(sample));
    });

    [Fact]
    public void RegularAndBoldAreChosenByFontWeight() => StaTest.Run(() =>
    {
        ThemeBrushTests.EnsureApplication();
        var family = new FontFamily(new Uri("pack://application:,,,/Editor;component/Fonts/"), "./#Noto Sans JP");
        var regular = new Typeface(family, FontStyles.Normal, FontWeights.Regular, FontStretches.Normal);
        var bold = new Typeface(family, FontStyles.Normal, FontWeights.Bold, FontStretches.Normal);
        Assert.True(regular.TryGetGlyphTypeface(out var regularGlyphs));
        Assert.True(bold.TryGetGlyphTypeface(out var boldGlyphs));
        Assert.Equal(FontWeights.Regular, regularGlyphs.Weight);
        Assert.Equal(FontWeights.Bold, boldGlyphs.Weight);
    });

    private static void AssertDockBrush(DockingManager manager, string dockKey, ResourceDictionary theme, string themeKey)
    {
        var resolved = manager.TryFindResource(new ComponentResourceKey(typeof(ResourceKeys), dockKey));
        var actual = Assert.IsType<SolidColorBrush>(resolved);
        var expected = Assert.IsType<Color>(theme[themeKey]);
        Assert.Equal(expected, actual.Color);
    }
}
