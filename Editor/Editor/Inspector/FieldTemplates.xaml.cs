using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using SDEngine.Editor.Core.Inspector.Fields;

namespace SDEngine.Editor.Inspector;

/// <summary>
/// 型ごとの部品の DataTemplate の、イベントの処理。ViewModel が値の丸めと Undo を持つので、ここは入力を渡すだけ。
/// スライダーのドラッグは、離したときに Undo 1 回。
/// </summary>
public partial class FieldTemplates : ResourceDictionary
{
    public FieldTemplates()
    {
        InitializeComponent();
    }

    private void OnSliderDragStarted(object sender, DragStartedEventArgs e)
    {
        switch (((FrameworkElement)sender).DataContext)
        {
            case FloatFieldViewModel floatField:
                floatField.BeginDrag();
                break;
            case IntFieldViewModel intField:
                intField.BeginDrag();
                break;
        }
    }

    private void OnSliderDragCompleted(object sender, DragCompletedEventArgs e)
    {
        switch (((FrameworkElement)sender).DataContext)
        {
            case FloatFieldViewModel floatField:
                floatField.EndDrag(commit: !e.Canceled);
                break;
            case IntFieldViewModel intField:
                intField.EndDrag(commit: !e.Canceled);
                break;
        }
    }

    // 読み込み時の値の設定（範囲の設定前の丸めなど）を、ユーザーの操作と見分けるため、マウスかキーボードで触っているときだけ渡す。
    private void OnSliderValueChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
    {
        var slider = (Slider)sender;
        if (!slider.IsMouseCaptureWithin && !slider.IsKeyboardFocused)
        {
            return;
        }
        switch (slider.DataContext)
        {
            case FloatFieldViewModel floatField:
                floatField.Drag((float)e.NewValue);
                break;
            case IntFieldViewModel intField:
                intField.Drag((int)Math.Round(e.NewValue));
                break;
        }
    }

    // LayerMask: ボタンで、同じ行のポップアップを開く。Nothing と Everything は、値を確定してポップアップを閉じる。
    private void OnLayerMaskButtonClick(object sender, RoutedEventArgs e)
    {
        if (((FrameworkElement)sender).Parent is Panel panel && panel.Children.OfType<Popup>().FirstOrDefault() is { } popup)
        {
            popup.PlacementTarget = (UIElement)sender;
            popup.IsOpen = true;
        }
    }

    private void OnLayerMaskNothingClick(object sender, RoutedEventArgs e)
    {
        ((LayerMaskFieldViewModel)((FrameworkElement)sender).DataContext).SelectNothing();
        ClosePopupOf((FrameworkElement)sender);
    }

    private void OnLayerMaskEverythingClick(object sender, RoutedEventArgs e)
    {
        ((LayerMaskFieldViewModel)((FrameworkElement)sender).DataContext).SelectEverything();
        ClosePopupOf((FrameworkElement)sender);
    }

    private static void ClosePopupOf(FrameworkElement element)
    {
        for (DependencyObject? current = element; current is not null; current = LogicalTreeHelper.GetParent(current))
        {
            if (current is Popup popup)
            {
                popup.IsOpen = false;
                return;
            }
        }
    }

    private void OnNumberKeyDown(object sender, KeyEventArgs e)
    {
        HandleNumberKey(sender, e);
    }

    // Enter で確定し、↑ ↓ で step だけ動かす。ほかの辞書の数の欄も、同じ動きにするために呼ぶ。
    internal static void HandleNumberKey(object sender, KeyEventArgs e)
    {
        var box = (TextBox)sender;
        switch (e.Key)
        {
            case Key.Enter:
                box.GetBindingExpression(TextBox.TextProperty)?.UpdateSource();
                e.Handled = true;
                break;
            case Key.Up or Key.Down:
                var sign = e.Key == Key.Up ? 1 : -1;
                switch (box.DataContext)
                {
                    case FloatFieldViewModel { Step: { } floatStep } floatField:
                        floatField.Commit(floatField.Value + (sign * floatStep));
                        e.Handled = true;
                        break;
                    case IntFieldViewModel { Step: { } intStep } intField:
                        intField.Commit(intField.Value + (sign * intStep));
                        e.Handled = true;
                        break;
                }
                break;
        }
    }

    // エンティティ参照の欄。受けるかどうかと割り当ては ViewModel が行う。ここは Hierarchy のドラッグの中身を読んで渡すだけ。
    private void OnEntityDragOver(object sender, DragEventArgs e)
    {
        var accepts = ((FrameworkElement)sender).DataContext is EntityReferenceFieldViewModel viewModel
            && AssetDragDrop.ReadEntities(e.Data) is [var id] && viewModel.CanAccept(id);
        e.Effects = accepts ? DragDropEffects.Link : DragDropEffects.None;
        e.Handled = true;
    }

    private void OnEntityDrop(object sender, DragEventArgs e)
    {
        if (((FrameworkElement)sender).DataContext is EntityReferenceFieldViewModel viewModel)
        {
            viewModel.Drop(AssetDragDrop.ReadEntities(e.Data));
        }
        e.Handled = true;
    }

    private void OnEntityPickClick(object sender, RoutedEventArgs e)
    {
        if (((FrameworkElement)sender).DataContext is EntityReferenceFieldViewModel viewModel)
        {
            AssetPickerWindow.Open(viewModel.CreatePicker());
        }
    }
}
