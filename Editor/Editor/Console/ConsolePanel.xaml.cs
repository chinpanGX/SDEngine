using System.Globalization;
using System.Windows.Controls;
using System.Windows.Data;
using SDEngine.Editor.Core.Console;
using SDEngine.Editor.Registration;

namespace SDEngine.Editor.Console;

/// <summary>Console パネルの画面（FR-CON-01）。ViewModel は <see cref="ConsoleViewModel"/>。</summary>
[EditorPanelView(typeof(ConsoleViewModel))]
public partial class ConsolePanel : UserControl
{
    public ConsolePanel()
    {
        InitializeComponent();
    }
}

/// <summary>Collapse のときの回数（2 以上）のときだけ、回数を出すための変換。</summary>
public sealed class GreaterThanOneConverter : IValueConverter
{
    public static GreaterThanOneConverter Instance { get; } = new();

    public object Convert(object value, Type targetType, object parameter, CultureInfo culture)
    {
        return value is int count && count > 1;
    }

    public object ConvertBack(object value, Type targetType, object parameter, CultureInfo culture)
    {
        throw new NotSupportedException();
    }
}
