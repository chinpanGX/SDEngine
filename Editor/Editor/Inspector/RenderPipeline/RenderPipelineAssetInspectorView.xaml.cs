using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using SDEngine.Editor.Core.Inspector.RenderPipeline;

namespace SDEngine.Editor.Inspector.RenderPipeline;

/// <summary>
/// Render Pipeline Asset の Inspector の行の DataTemplate の、イベントの処理。編集と Undo は ViewModel が行うので、ここは操作を渡すだけ。
/// </summary>
public partial class RenderPipelineAssetInspectorView : ResourceDictionary
{
    public RenderPipelineAssetInspectorView()
    {
        InitializeComponent();
    }

    private void OnReferenceDragOver(object sender, DragEventArgs e)
    {
        var accepts = ((FrameworkElement)sender).DataContext is RenderPipelineAssetReferenceRow row
            && row.CanAccept(AssetDragDrop.ReadAsset(e.Data));
        e.Effects = accepts ? DragDropEffects.Link : DragDropEffects.None;
        e.Handled = true;
    }

    private void OnReferenceDrop(object sender, DragEventArgs e)
    {
        if (((FrameworkElement)sender).DataContext is RenderPipelineAssetReferenceRow row)
        {
            row.Drop(AssetDragDrop.ReadAsset(e.Data));
        }
        e.Handled = true;
    }

    private void OnReferencePickClick(object sender, RoutedEventArgs e)
    {
        if (((FrameworkElement)sender).DataContext is RenderPipelineAssetReferenceRow row)
        {
            AssetPickerWindow.Open(row.CreatePicker());
        }
    }

    private void OnFeatureAddClick(object sender, RoutedEventArgs e)
    {
        if (sender is not Button { DataContext: RenderPipelineAssetFeaturesRow row } button)
        {
            return;
        }
        var menu = new ContextMenu { PlacementTarget = button };
        foreach (var name in row.AddableFeatures)
        {
            var item = new MenuItem { Header = name };
            AutomationProperties.SetAutomationId(item, $"{row.AutomationId}.Option.{name}");
            item.Click += (_, _) => row.Add(name);
            menu.Items.Add(item);
        }
        if (menu.Items.Count > 0)
        {
            menu.IsOpen = true;
        }
    }

    private void OnFeatureRemoveClick(object sender, RoutedEventArgs e)
    {
        if (sender is Button { DataContext: RenderPipelineAssetFeatureItem item } button && FindRow(button) is { } row)
        {
            row.Remove(item.Name);
        }
    }

    private static RenderPipelineAssetFeaturesRow? FindRow(DependencyObject start)
    {
        for (var current = start; current is not null; current = VisualTreeHelper.GetParent(current))
        {
            if (current is FrameworkElement { DataContext: RenderPipelineAssetFeaturesRow row })
            {
                return row;
            }
        }
        return null;
    }
}
