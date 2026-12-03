using System.Xml;
using System.Xml.Linq;
using Xunit;

namespace SDEngine.Editor.Tests.Theme;

/// <summary>テーマのファイル以外の XAML のローカルのスタイルが、テーマに暗黙のスタイルがある型なら BasedOn を持つ。</summary>
public sealed class LocalStyleBasedOnTests
{
    private static readonly XNamespace XamlNamespace = "http://schemas.microsoft.com/winfx/2006/xaml";

    private static string ControlStylesXaml { get; } = Path.Combine(ThemeFile.EditorSourceRoot, "Editor", "Themes", "ControlStyles.xaml");

    [Fact]
    public void LocalStylesForThemedTypesHaveBasedOn()
    {
        var themed = ImplicitStyleTypes(ControlStylesXaml);
        var themes = $"{Path.DirectorySeparatorChar}Themes{Path.DirectorySeparatorChar}";
        var offenders = SourceFiles.Under(ThemeFile.EditorSourceRoot, "*.xaml")
            .Where(path => !path.Contains(themes, StringComparison.Ordinal))
            .SelectMany(path => WithoutBasedOn(path, themed))
            .ToList();
        Assert.Empty(offenders);
    }

    [Fact]
    public void ThemeHasImplicitStylesForInputParts()
    {
        var themed = ImplicitStyleTypes(ControlStylesXaml);
        foreach (var type in new[] { "ComboBox", "ComboBoxItem", "ListBoxItem", "TreeViewItem", "TextBox", "MenuItem" })
        {
            Assert.Contains(type, themed);
        }
    }

    [Fact]
    public void FinderDetectsAStyleWithoutBasedOn()
    {
        var path = Path.Combine(Path.GetTempPath(), $"LocalStyleBasedOnTests_{Guid.NewGuid():N}.xaml");
        File.WriteAllText(path, """
            <UserControl xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
                         xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
                <UserControl.Resources>
                    <Style x:Key="A" TargetType="ListBoxItem" />
                    <Style TargetType="{x:Type TreeViewItem}" />
                    <Style TargetType="ListBoxItem" BasedOn="{StaticResource {x:Type ListBoxItem}}" />
                    <Style TargetType="TextBlock" />
                </UserControl.Resources>
            </UserControl>
            """);
        try
        {
            var found = WithoutBasedOn(path, new HashSet<string> { "ListBoxItem", "TreeViewItem" }).ToList();
            Assert.Equal(2, found.Count);
        }
        finally
        {
            File.Delete(path);
        }
    }

    /// <summary>ControlStyles.xaml の x:Key の無い Style の TargetType を集める。</summary>
    internal static HashSet<string> ImplicitStyleTypes(string path)
    {
        return XDocument.Load(path).Descendants()
            .Where(element => element.Name.LocalName == "Style" && element.Attribute(XamlNamespace + "Key") is null)
            .Select(element => TypeName(element.Attribute("TargetType")?.Value))
            .Where(type => type.Length > 0)
            .ToHashSet(StringComparer.Ordinal);
    }

    /// <summary>themed の型に向けた Style で BasedOn の無いものを、「ファイル:行 型」の形で返す。</summary>
    internal static IEnumerable<string> WithoutBasedOn(string path, IReadOnlySet<string> themed)
    {
        return XDocument.Load(path, LoadOptions.SetLineInfo).Descendants()
            .Where(element => element.Name.LocalName == "Style" && element.Attribute("BasedOn") is null)
            .Select(element => (Element: element, Type: TypeName(element.Attribute("TargetType")?.Value)))
            .Where(style => themed.Contains(style.Type))
            .Select(style => $"{path}:{((IXmlLineInfo)style.Element).LineNumber} {style.Type}");
    }

    /// <summary>"ListBoxItem" と "{x:Type ListBoxItem}" を同じ名前にする。</summary>
    private static string TypeName(string? targetType)
    {
        var name = (targetType ?? string.Empty).Trim();
        if (name.StartsWith("{x:Type ", StringComparison.Ordinal) && name.EndsWith('}'))
        {
            name = name["{x:Type ".Length..^1].Trim();
        }
        return name;
    }
}
