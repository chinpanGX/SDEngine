using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Rows;

namespace SDEngine.Editor.Inspector;

/// <summary>Rect Transform のアンカーのプリセットの行の DataTemplate の、イベントの処理。値の計算と Undo は ViewModel が行う。</summary>
public partial class RectTransformEditor : ResourceDictionary
{
    public RectTransformEditor()
    {
        InitializeComponent();
    }

    private void OnPresetButtonClick(object sender, RoutedEventArgs e)
    {
        if (((FrameworkElement)sender).Parent is Panel panel && panel.Children.OfType<Popup>().FirstOrDefault() is { } popup)
        {
            popup.PlacementTarget = (UIElement)sender;
            popup.IsOpen = true;
        }
    }

    // キーボードで選べるように、開いたら今の設定のボタンにフォーカスを移す。どれとも合わなければ、先頭に移す。
    // 矢印キーと Tab で動き、Enter か Space で選ぶ。開く前は、中身がまだ窓に載っていないので、フォーカスを移せない。
    private void OnPresetPopupOpened(object? sender, EventArgs e)
    {
        var popup = (Popup)sender!;
        var current = (popup.DataContext as AnchorPresetRowViewModel)?.Current;
        var items = ((popup.Child as Decorator)?.Child as Panel)?.Children.OfType<ItemsControl>().FirstOrDefault();
        if (current is not null && items?.ItemContainerGenerator.ContainerFromItem(current) is { } container
            && VisualTreeHelper.GetChildrenCount(container) > 0 && VisualTreeHelper.GetChild(container, 0) is UIElement button)
        {
            button.Focus();
        }
        else
        {
            popup.Child?.MoveFocus(new TraversalRequest(FocusNavigationDirection.First));
        }
    }

    private void OnPresetPopupKeyDown(object sender, KeyEventArgs e)
    {
        OnPresetEnterRepeat(sender, e);
        if (e.Key == Key.Escape && PopupOf((DependencyObject)sender) is { } popup)
        {
            ClosePresetPopup(popup);
            e.Handled = true;
        }
    }

    // Enter を押し続けたときの自動リピートを捨てる。開くとフォーカスが一覧に移り、選ぶと行のボタンに戻る。
    // 捨てないと、押し続けた Enter で、開いた直後に今の設定を選び直し、選んだ直後に一覧を開き直す。
    private void OnPresetEnterRepeat(object sender, KeyEventArgs e)
    {
        if (e.Key == Key.Enter && e.IsRepeat)
        {
            e.Handled = true;
        }
    }

    // 閉じたら、行のボタンにフォーカスを戻す。戻さないと、キーボードの操作を続けられない。
    private static void ClosePresetPopup(Popup popup)
    {
        popup.IsOpen = false;
        popup.PlacementTarget?.Focus();
    }

    // Alt を押しながら選ぶと、位置と大きさも親に合わせる。選んだら、ポップアップを閉じる。
    private void OnPresetClick(object sender, RoutedEventArgs e)
    {
        var button = (FrameworkElement)sender;
        if (button.DataContext is not AnchorPreset preset || PopupOf(button) is not { DataContext: AnchorPresetRowViewModel row } popup)
        {
            return;
        }
        row.Select(preset, Keyboard.Modifiers.HasFlag(ModifierKeys.Alt));
        ClosePresetPopup(popup);
    }

    // ポップアップの中身は、別の窓の見た目の木にある。見た目の木の根まで上がると、論理の親がポップアップになる。
    private static Popup? PopupOf(DependencyObject element)
    {
        for (var current = element; current is not null; current = VisualTreeHelper.GetParent(current) ?? LogicalTreeHelper.GetParent(current))
        {
            if (current is Popup popup)
            {
                return popup;
            }
        }
        return null;
    }
}
