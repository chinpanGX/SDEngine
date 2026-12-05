using System.Windows;

namespace SDEngine.Editor.Themes;

/// <summary>
/// ツールバーのボタンを、選択の青で塗る印。押し込んだままにならない <c>Button</c>（再生、一時停止）に使う。
/// 塗りは ControlStyles.xaml の ToolBar のボタンのスタイルが行い、UI 自動化には <c>ItemStatus</c> の <see cref="StatusText"/> で出す。
/// </summary>
public static class ToolHighlight
{
    /// <summary>塗っているあいだの <c>AutomationProperties.ItemStatus</c>。</summary>
    public const string StatusText = "Highlighted";

    public static readonly DependencyProperty IsOnProperty = DependencyProperty.RegisterAttached(
        "IsOn", typeof(bool), typeof(ToolHighlight), new PropertyMetadata(false));

    public static bool GetIsOn(DependencyObject element) => (bool)element.GetValue(IsOnProperty);

    public static void SetIsOn(DependencyObject element, bool value) => element.SetValue(IsOnProperty, value);
}
