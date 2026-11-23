using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using SDEngine.Editor.Core.Inspector.Material;

namespace SDEngine.Editor.Inspector.Material;

/// <summary>
/// Material（Lit）の Inspector の行の DataTemplate（FR-INS-08）の、イベントの処理。値の丸めと Undo は ViewModel が行うので、ここは入力を渡すだけ。
/// スライダーのドラッグは、離したときに Undo 1 回（D-EDT-10）。
/// </summary>
public partial class LitMaterialInspectorView : ResourceDictionary
{
    public LitMaterialInspectorView()
    {
        InitializeComponent();
    }

    private void OnSliderDragStarted(object sender, DragStartedEventArgs e)
    {
        if (((FrameworkElement)sender).DataContext is MaterialSliderRowViewModel row)
        {
            row.BeginDrag();
        }
    }

    private void OnSliderDragCompleted(object sender, DragCompletedEventArgs e)
    {
        if (((FrameworkElement)sender).DataContext is MaterialSliderRowViewModel row)
        {
            row.EndDrag();
        }
    }

    private void OnSliderValueChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
    {
        var slider = (Slider)sender;
        // 利用者の操作だけを ViewModel に渡す（Undo や読み直しでの値の変更は渡さない）。
        if (!slider.IsMouseCaptureWithin && !slider.IsKeyboardFocused)
        {
            return;
        }
        if (slider.DataContext is MaterialSliderRowViewModel row)
        {
            row.Value = (float)e.NewValue;
        }
    }

    // Enter で確定する（欄の値を ViewModel に渡す）。
    private void OnNumberKeyDown(object sender, KeyEventArgs e)
    {
        if (e.Key == Key.Enter && sender is TextBox box)
        {
            box.GetBindingExpression(TextBox.TextProperty)?.UpdateSource();
        }
    }

    private void OnTextureDragOver(object sender, DragEventArgs e)
    {
        var accepts = ((FrameworkElement)sender).DataContext is MaterialTextureRowViewModel row && row.CanAccept(AssetDragDrop.ReadAsset(e.Data));
        e.Effects = accepts ? DragDropEffects.Link : DragDropEffects.None;
        e.Handled = true;
    }

    private void OnTextureDrop(object sender, DragEventArgs e)
    {
        if (((FrameworkElement)sender).DataContext is MaterialTextureRowViewModel row && AssetDragDrop.ReadAsset(e.Data) is { } data && row.CanAccept(data))
        {
            row.Assign(data);
        }
        e.Handled = true;
    }

    private void OnTexturePickClick(object sender, RoutedEventArgs e)
    {
        if (((FrameworkElement)sender).DataContext is MaterialTextureRowViewModel row)
        {
            AssetPickerWindow.Open(row.CreatePicker());
        }
    }
}
