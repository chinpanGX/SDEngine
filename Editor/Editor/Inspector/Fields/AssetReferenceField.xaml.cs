using System.Windows;
using System.Windows.Controls;
using SDEngine.Editor.Core.Inspector.Fields;

namespace SDEngine.Editor.Inspector;

/// <summary>
/// アセット参照の欄（FR-INS-07）。ドロップは、受けるかどうかも割り当ても ViewModel（<see cref="AssetReferenceFieldViewModel"/>）が行うので、
/// ここは WPF のドラッグの中身を読んで渡すだけ。受けられないものの上では、禁止の印を出す。
/// </summary>
public partial class AssetReferenceField : UserControl
{
    public AssetReferenceField()
    {
        InitializeComponent();
    }

    private AssetReferenceFieldViewModel? ViewModel => DataContext as AssetReferenceFieldViewModel;

    private void OnDragOver(object sender, DragEventArgs e)
    {
        var accepts = ViewModel is { } viewModel && viewModel.CanAccept(AssetDragDrop.ReadAsset(e.Data));
        e.Effects = accepts ? DragDropEffects.Link : DragDropEffects.None;
        Box.BorderBrush = (System.Windows.Media.Brush)FindResource(accepts ? "SelectionBackgroundBrush" : "BorderColorBrush");
        e.Handled = true;
    }

    private void OnDragLeave(object sender, DragEventArgs e)
    {
        Box.BorderBrush = (System.Windows.Media.Brush)FindResource("BorderColorBrush");
    }

    private void OnDrop(object sender, DragEventArgs e)
    {
        Box.BorderBrush = (System.Windows.Media.Brush)FindResource("BorderColorBrush");
        ViewModel?.Drop(AssetDragDrop.ReadAsset(e.Data));
        e.Handled = true;
    }

    private void OnPickClick(object sender, RoutedEventArgs e)
    {
        if (ViewModel is { } viewModel)
        {
            AssetPickerWindow.Open(viewModel.CreatePicker());
        }
    }

    private void OnOpenClick(object sender, RoutedEventArgs e)
    {
        ViewModel?.Open();
    }
}
