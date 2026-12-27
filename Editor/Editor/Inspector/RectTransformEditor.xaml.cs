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

    // Alt を押しながら選ぶと、位置と大きさも親に合わせる。選んだら、ポップアップを閉じる。
    private void OnPresetClick(object sender, RoutedEventArgs e)
    {
        var button = (FrameworkElement)sender;
        if (button.DataContext is not AnchorPreset preset || PopupOf(button) is not { DataContext: AnchorPresetRowViewModel row } popup)
        {
            return;
        }
        row.Select(preset, Keyboard.Modifiers.HasFlag(ModifierKeys.Alt));
        popup.IsOpen = false;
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
