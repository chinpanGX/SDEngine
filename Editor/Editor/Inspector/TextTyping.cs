using System.Windows;
using System.Windows.Controls;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Rows;

namespace SDEngine.Editor.Inspector;

/// <summary>
/// 文字を打っている途中かを、欄の ViewModel の <c>IsTyping</c> に入れる添付プロパティ。
/// 再生中は、ランタイムから値が届き続ける。打っている途中に値の変更が知らされると、結び付けが文字を書き戻して、打った文字が消える。
/// フォーカスが外れたときに確定する（<c>UpdateSourceTrigger=LostFocus</c>）<see cref="TextBox"/> に付ける。
/// </summary>
public static class TextTyping
{
    public static readonly DependencyProperty IsEnabledProperty = DependencyProperty.RegisterAttached(
        "IsEnabled", typeof(bool), typeof(TextTyping), new PropertyMetadata(false, OnIsEnabledChanged));

    public static bool GetIsEnabled(DependencyObject element)
    {
        return (bool)element.GetValue(IsEnabledProperty);
    }

    public static void SetIsEnabled(DependencyObject element, bool value)
    {
        element.SetValue(IsEnabledProperty, value);
    }

    private static void OnIsEnabledChanged(DependencyObject element, DependencyPropertyChangedEventArgs e)
    {
        if (element is not TextBox box)
        {
            return;
        }
        box.TextChanged -= OnTextChanged;
        box.LostFocus -= OnLostFocus;
        if ((bool)e.NewValue)
        {
            box.TextChanged += OnTextChanged;
            box.LostFocus += OnLostFocus;
        }
    }

    // 打った文字は、まだ ViewModel に書かれていない（IsDirty）。届いた値で文字が変わったときは、書かれているので偽のまま。
    private static void OnTextChanged(object sender, TextChangedEventArgs e)
    {
        var box = (TextBox)sender;
        SetTyping(box, box.GetBindingExpression(TextBox.TextProperty)?.IsDirty == true);
    }

    private static void OnLostFocus(object sender, RoutedEventArgs e)
    {
        var box = (TextBox)sender;
        // 結び付けの書き込みが、このハンドラより後になることがある。先に偽に戻すと、値の知らせで文字が書き戻され、打った値が消える。
        if (box.GetBindingExpression(TextBox.TextProperty) is { IsDirty: true } binding)
        {
            binding.UpdateSource();
        }
        // 数として読めない文字は書かれない。偽に戻して、今の値を出す。
        SetTyping(box, false);
    }

    private static void SetTyping(TextBox box, bool isTyping)
    {
        switch (box.DataContext)
        {
            case VectorComponentViewModel component:
                component.IsTyping = isTyping;
                break;
            case FieldRowViewModel row:
                row.IsTyping = isTyping;
                break;
            case EntityHeaderViewModel header:
                header.IsTyping = isTyping;
                break;
        }
    }
}
