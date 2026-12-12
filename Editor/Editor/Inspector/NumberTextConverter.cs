using System.Globalization;
using System.Windows;
using System.Windows.Data;
using SDEngine.Editor.Core.Inspector;

namespace SDEngine.Editor.Inspector;

/// <summary>Inspector の数値の欄の文字と値の変換。表示は NumberText（負の 0 を「0」）、入力は今までの StringFormat の結び付きと同じく文字を値の型に直す。</summary>
public sealed class NumberTextConverter : IValueConverter
{
    public static NumberTextConverter Instance { get; } = new();

    public object Convert(object value, Type targetType, object parameter, CultureInfo culture)
    {
        return value is IConvertible number ? NumberText.Format(System.Convert.ToDouble(number, culture), culture) : DependencyProperty.UnsetValue;
    }

    public object ConvertBack(object value, Type targetType, object parameter, CultureInfo culture)
    {
        // 直せない文字は UnsetValue にして、既定の変換の失敗と同じく値を変えずに検証エラーにする
        if (value is not string text || !double.TryParse(text, NumberStyles.Float | NumberStyles.AllowThousands, culture, out var number))
        {
            return DependencyProperty.UnsetValue;
        }
        var type = Nullable.GetUnderlyingType(targetType) ?? targetType;
        return type == typeof(float) ? (float)number : type == typeof(double) ? number : System.Convert.ChangeType(number, type, culture);
    }
}
