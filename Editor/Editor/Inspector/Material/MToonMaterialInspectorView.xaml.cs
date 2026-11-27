using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using SDEngine.Editor.Core.Inspector.Material;

namespace SDEngine.Editor.Inspector.Material;

/// <summary>MToon の Inspector の行の DataTemplate（FR-TOON-07）の、イベントの処理。入力を ViewModel に渡すだけ。ドラッグは離したときに Undo 1 回。</summary>
public partial class MToonMaterialInspectorView : ResourceDictionary
{
    public MToonMaterialInspectorView()
    {
        InitializeComponent();
    }

    private void OnSliderDragStarted(object sender, DragStartedEventArgs e)
    {
        if (((FrameworkElement)sender).DataContext is MToonSliderRowViewModel row)
        {
            row.BeginDrag();
        }
    }

    private void OnSliderDragCompleted(object sender, DragCompletedEventArgs e)
    {
        if (((FrameworkElement)sender).DataContext is MToonSliderRowViewModel row)
        {
            row.EndDrag();
        }
    }

    private void OnSliderValueChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
    {
        var slider = (Slider)sender;
        // 利用者の操作だけを渡す（Undo や読み直しでの値の変更は渡さない）。
        if (!slider.IsMouseCaptureWithin && !slider.IsKeyboardFocused)
        {
            return;
        }
        if (slider.DataContext is MToonSliderRowViewModel row)
        {
            row.Value = (float)e.NewValue;
        }
    }

    private void OnNumberKeyDown(object sender, KeyEventArgs e)
    {
        if (e.Key == Key.Enter && sender is TextBox box)
        {
            box.GetBindingExpression(TextBox.TextProperty)?.UpdateSource();
        }
    }

    private void OnTextureDragOver(object sender, DragEventArgs e)
    {
        var accepts = ((FrameworkElement)sender).DataContext is MToonTextRowViewModel row && row.CanAccept(AssetDragDrop.ReadAsset(e.Data));
        e.Effects = accepts ? DragDropEffects.Link : DragDropEffects.None;
        e.Handled = true;
    }

    private void OnTextureDrop(object sender, DragEventArgs e)
    {
        if (((FrameworkElement)sender).DataContext is MToonTextRowViewModel row && AssetDragDrop.ReadAsset(e.Data) is { } data && row.CanAccept(data))
        {
            row.Assign(data);
        }
        e.Handled = true;
    }

    private void OnTexturePickClick(object sender, RoutedEventArgs e)
    {
        if (((FrameworkElement)sender).DataContext is MToonTextRowViewModel row)
        {
            AssetPickerWindow.Open(row.CreatePicker());
        }
    }
}
