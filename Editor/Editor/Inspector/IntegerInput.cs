using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;

namespace SDEngine.Editor.Inspector;

/// <summary>
/// 整数の欄で、打った文字のうち数字と「-」のほかを捨てる。
/// 貼り付けと UI Automation の Value は止めない。小数は、値を受ける側が切り捨てる。
/// </summary>
public static class IntegerInput
{
    public static readonly DependencyProperty IsEnabledProperty = DependencyProperty.RegisterAttached(
        "IsEnabled", typeof(bool), typeof(IntegerInput), new PropertyMetadata(false, OnIsEnabledChanged));

    public static bool GetIsEnabled(DependencyObject element) => (bool)element.GetValue(IsEnabledProperty);

    public static void SetIsEnabled(DependencyObject element, bool value) => element.SetValue(IsEnabledProperty, value);

    private static void OnIsEnabledChanged(DependencyObject element, DependencyPropertyChangedEventArgs e)
    {
        if (element is not TextBox box)
        {
            return;
        }
        box.PreviewTextInput -= OnPreviewTextInput;
        if ((bool)e.NewValue)
        {
            box.PreviewTextInput += OnPreviewTextInput;
        }
    }

    private static void OnPreviewTextInput(object sender, TextCompositionEventArgs e)
    {
        e.Handled = e.Text.Any(character => !char.IsAsciiDigit(character) && character != '-');
    }
}
