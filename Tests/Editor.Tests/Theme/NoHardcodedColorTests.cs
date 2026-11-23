using Xunit;

namespace SDEngine.Editor.Tests.Theme;

/// <summary>受け入れ条件 2。テーマのファイル以外に、色の直書きが無い。</summary>
public sealed class NoHardcodedColorTests
{
    [Fact]
    public void NoColorLiteralsOutsideTheThemeFile()
    {
        var offenders = SourceFiles.Under(ThemeFile.EditorSourceRoot, "*.xaml", "*.cs")
            .Where(path => !path.EndsWith("DarkTheme.xaml", StringComparison.Ordinal))
            .SelectMany(ColorLiteralFinder.Find)
            .ToList();
        Assert.Empty(offenders);
    }

    [Fact]
    public void ThemeFileIsInsideTheSearchedRange()
    {
        Assert.Contains(ThemeFile.DarkThemeXaml, SourceFiles.Under(ThemeFile.EditorSourceRoot, "*.xaml"));
    }

    [Theory]
    [InlineData("<Border Background=\"#383838\" />")]
    [InlineData("<Border Background=\"#FF383838\" />")]
    [InlineData("<Border Background=\"#333\" />")]
    [InlineData("<Border Background=\"Red\" />")]
    [InlineData("<Rectangle Fill=\"Black\" />")]
    [InlineData("var c = Color.FromRgb(1, 2, 3);")]
    [InlineData("var c = Color.FromArgb(255, 1, 2, 3);")]
    [InlineData("var b = Brushes.Red;")]
    [InlineData("var c = Colors.Black;")]
    public void FinderDetectsALiteral(string line)
    {
        using var temp = new TempFile(line);
        Assert.Single(ColorLiteralFinder.Find(temp.Path));
    }

    [Theory]
    [InlineData("<Border Background=\"{DynamicResource PanelBackgroundBrush}\" />")]
    [InlineData("<TextBlock Text=\"&#xE764;\" />")]
    [InlineData("#region 色")]
    [InlineData("// #nullable enable")]
    public void FinderIgnoresNonLiterals(string line)
    {
        using var temp = new TempFile(line);
        Assert.Empty(ColorLiteralFinder.Find(temp.Path));
    }

    private sealed class TempFile : IDisposable
    {
        public TempFile(string content)
        {
            // 拡張子で XAML の属性の検査を切り替えるので、XAML の形の行は .xaml に、C# の行は .cs に置く
            var extension = content.TrimStart().StartsWith('<') ? ".xaml" : ".cs";
            Path = System.IO.Path.Combine(System.IO.Path.GetTempPath(), $"{Guid.NewGuid():N}{extension}");
            File.WriteAllText(Path, content);
        }

        public string Path { get; }

        public void Dispose() => File.Delete(Path);
    }
}
