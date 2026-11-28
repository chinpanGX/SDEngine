using System.Text.RegularExpressions;

namespace SDEngine.Editor.Tests.Theme;

/// <summary>ソースの中の色の直書きを探す。# の 16 進、Color.From 系、Colors / Brushes、XAML の色の属性への直接の値を直書きとみなす。</summary>
internal static partial class ColorLiteralFinder
{
    // # の 16 進（3、4、6、8 桁）。HTML の実体参照（&#xE764;）は # の直後が x なので当たらない。
    [GeneratedRegex(@"#(?:[0-9A-Fa-f]{8}|[0-9A-Fa-f]{6}|[0-9A-Fa-f]{3,4})(?![0-9A-Za-z])")]
    private static partial Regex HexColor();

    [GeneratedRegex(@"Color\.From(?:Rgb|Argb|ScRgb)|\bColors\.|\bBrushes\.")]
    private static partial Regex ColorApi();

    // XAML の色の属性に、{ で始まらない値を書いたもの
    [GeneratedRegex(@"\b(?:Background|Foreground|BorderBrush|Fill|Stroke)\s*=\s*""(?!\{)")]
    private static partial Regex ColorAttribute();

    public static IEnumerable<string> Find(string path)
    {
        var lines = File.ReadAllLines(path);
        for (var i = 0; i < lines.Length; i++)
        {
            var line = lines[i];
            if (HexColor().IsMatch(line) || ColorApi().IsMatch(line)
                || (path.EndsWith(".xaml", StringComparison.OrdinalIgnoreCase) && ColorAttribute().IsMatch(line)))
            {
                yield return $"{path}({i + 1}): {line.Trim()}";
            }
        }
    }
}
