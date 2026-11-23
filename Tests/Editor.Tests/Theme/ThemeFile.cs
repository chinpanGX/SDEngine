using System.Globalization;
using System.Xml.Linq;

namespace SDEngine.Editor.Tests.Theme;

/// <summary>テーマの XAML を XML として読む（WPF は使わない）。</summary>
internal static class ThemeFile
{
    private static readonly XNamespace XamlNamespace = "http://schemas.microsoft.com/winfx/2006/xaml";

    /// <summary>テーマのファイルの場所。</summary>
    public static string DarkThemeXaml { get; } = Path.Combine(RepoFile.Root, "Editor", "Editor", "Themes", "DarkTheme.xaml");

    /// <summary>Editor のソースの根（色の直書きを探す範囲）。</summary>
    public static string EditorSourceRoot { get; } = Path.Combine(RepoFile.Root, "Editor");

    /// <summary>&lt;Color x:Key="..."&gt;#RRGGBB&lt;/Color&gt; を、キーと値の表にして返す。</summary>
    public static Dictionary<string, string> ReadColors(string path)
    {
        var document = XDocument.Load(path);
        return document.Descendants()
            .Where(element => element.Name.LocalName == "Color" && element.Attribute(XamlNamespace + "Key") is not null)
            .ToDictionary(element => element.Attribute(XamlNamespace + "Key")!.Value, element => element.Value.Trim());
    }

    /// <summary>"#RRGGBB" を 0〜255 の 3 成分にする。</summary>
    public static (int R, int G, int B) ParseRgb(string hex)
    {
        if (hex.Length != 7 || hex[0] != '#')
        {
            throw new FormatException($"#RRGGBB の形ではない: {hex}");
        }
        return (
            int.Parse(hex.AsSpan(1, 2), NumberStyles.HexNumber, CultureInfo.InvariantCulture),
            int.Parse(hex.AsSpan(3, 2), NumberStyles.HexNumber, CultureInfo.InvariantCulture),
            int.Parse(hex.AsSpan(5, 2), NumberStyles.HexNumber, CultureInfo.InvariantCulture));
    }
}
