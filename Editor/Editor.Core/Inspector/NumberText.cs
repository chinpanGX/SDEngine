using System.Globalization;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>Inspector の数値の欄に出す文字。保存の書き方（FloatText）とは別で、表示だけに使う。</summary>
public static class NumberText
{
    /// <summary>有効数字 6 桁（今までの StringFormat=G6 と同じ）。負の 0 は「-0」でなく「0」と書く。</summary>
    public static string Format(double value, CultureInfo culture)
    {
        return value == 0 ? 0.0.ToString(culture) : value.ToString("G6", culture);
    }

    public static string Format(double value) => Format(value, CultureInfo.CurrentCulture);
}
