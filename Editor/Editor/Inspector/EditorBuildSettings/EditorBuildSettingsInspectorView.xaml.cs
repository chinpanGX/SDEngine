using System.Windows;
using SDEngine.Editor.Core.Inspector.EditorBuildSettings;

namespace SDEngine.Editor.Inspector.EditorBuildSettings;

/// <summary>書き出すシーンの一覧の Inspector の DataTemplate。編集と Undo は ViewModel が行う。</summary>
public partial class EditorBuildSettingsInspectorView : ResourceDictionary
{
    public EditorBuildSettingsInspectorView()
    {
        InitializeComponent();
    }

    private void OnDragOver(object sender, DragEventArgs e)
    {
        var accepts = ((FrameworkElement)sender).DataContext is EditorBuildSettingsInspectorViewModel view
            && view.CanAccept(AssetDragDrop.ReadAsset(e.Data));
        e.Effects = accepts ? DragDropEffects.Link : DragDropEffects.None;
        e.Handled = true;
    }

    private void OnDrop(object sender, DragEventArgs e)
    {
        if (((FrameworkElement)sender).DataContext is EditorBuildSettingsInspectorViewModel view)
        {
            view.Drop(AssetDragDrop.ReadAsset(e.Data));
        }
        e.Handled = true;
    }

    private void OnAddClick(object sender, RoutedEventArgs e)
    {
        if (((FrameworkElement)sender).DataContext is EditorBuildSettingsInspectorViewModel view)
        {
            AssetPickerWindow.Open(view.CreatePicker());
        }
    }
}
