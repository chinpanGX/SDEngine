using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using SDEngine.Editor.Core.Inspector.Volume;

namespace SDEngine.Editor.Inspector.Volume;

/// <summary>
/// Volume の Inspector の行の DataTemplate（FR-INS-06）の、イベントの処理。編集と Undo は ViewModel が行うので、ここは操作を渡すだけ。
/// Add Override は、開くたびに新しい <see cref="AddOverrideViewModel"/> を作り（検索文字は空から始まる）、閉じたら捨てる。
/// </summary>
public partial class VolumeEditorView : ResourceDictionary
{
    public VolumeEditorView()
    {
        InitializeComponent();
    }

    // ⋮ は左クリックでメニューを開く（右クリックの既定のままだと、押しても何も起きないように見える）。
    private void OnOverrideMenuClick(object sender, RoutedEventArgs e)
    {
        if (sender is Button { ContextMenu: { } menu } button)
        {
            menu.DataContext = button.DataContext;
            menu.PlacementTarget = button;
            menu.Placement = PlacementMode.Bottom;
            menu.IsOpen = true;
        }
    }

    private void OnAddOverrideClick(object sender, RoutedEventArgs e)
    {
        var button = (Button)sender;
        if (button.Parent is Panel panel && panel.Children.OfType<Popup>().FirstOrDefault() is { } popup
            && (button.DataContext as VolumeOverridesRowViewModel)?.CreateAddOverride() is { } viewModel)
        {
            var content = new AddOverridePopup { DataContext = viewModel };
            content.Added += (_, _) => popup.IsOpen = false;
            popup.Child = content;
            popup.PlacementTarget = button;
            popup.IsOpen = true;
        }
    }

    private void OnAddOverrideClosed(object? sender, EventArgs e)
    {
        var popup = (Popup)sender!;
        if (popup.Child is AddOverridePopup { DataContext: IDisposable viewModel } content)
        {
            viewModel.Dispose();
            content.DataContext = null;
        }
        popup.Child = null;
    }

    // Profile の欄（FR-INS-07）。受けるかどうかと割り当ては ViewModel が行う。ここは WPF のドラッグの中身を読んで渡すだけ。
    private void OnProfileDragOver(object sender, DragEventArgs e)
    {
        var accepts = ((FrameworkElement)sender).DataContext is VolumeProfileRowViewModel row
            && row.CanAccept(AssetDragDrop.ReadAsset(e.Data));
        e.Effects = accepts ? DragDropEffects.Link : DragDropEffects.None;
        e.Handled = true;
    }

    private void OnProfileDrop(object sender, DragEventArgs e)
    {
        if (((FrameworkElement)sender).DataContext is VolumeProfileRowViewModel row)
        {
            row.Drop(AssetDragDrop.ReadAsset(e.Data));
        }
        e.Handled = true;
    }

    private void OnProfilePickClick(object sender, RoutedEventArgs e)
    {
        if (((FrameworkElement)sender).DataContext is VolumeProfileRowViewModel row)
        {
            AssetPickerWindow.Open(row.CreatePicker());
        }
    }
}
