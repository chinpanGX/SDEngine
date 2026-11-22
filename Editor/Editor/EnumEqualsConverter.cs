using System.Globalization;
using System.Windows.Data;

namespace SDEngine.Editor;

/// <summary>列挙型の値が、パラメータの名前と同じなら true。ツールバーの、選ばれたボタンの表示に使う（一方向）。</summary>
public sealed class EnumEqualsConverter : IValueConverter
{
    public object Convert(object value, Type targetType, object parameter, CultureInfo culture)
    {
        return value is not null && string.Equals(value.ToString(), parameter as string, StringComparison.Ordinal);
    }

    public object ConvertBack(object value, Type targetType, object parameter, CultureInfo culture)
    {
        throw new NotSupportedException();
    }
}
