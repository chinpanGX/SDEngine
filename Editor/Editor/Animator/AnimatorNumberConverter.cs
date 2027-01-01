using System.Globalization;
using System.Windows.Data;
using SDEngine.Editor.Inspector;

namespace SDEngine.Editor.Animator;

/// <summary>Animator のパラメータの数の欄。NaN（再生中の、有限でない Float）を「—」で出す。ほかは Inspector の数の欄と同じ。</summary>
public sealed class AnimatorNumberConverter : IValueConverter
{
    public const string NotANumberText = "—";

    public static AnimatorNumberConverter Instance { get; } = new();

    public object Convert(object value, Type targetType, object parameter, CultureInfo culture)
    {
        return value is double number && double.IsNaN(number)
            ? NotANumberText
            : NumberTextConverter.Instance.Convert(value, targetType, parameter, culture);
    }

    public object ConvertBack(object value, Type targetType, object parameter, CultureInfo culture)
    {
        return NumberTextConverter.Instance.ConvertBack(value, targetType, parameter, culture);
    }
}
