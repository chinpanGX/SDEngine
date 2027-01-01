using System.Windows;
using System.Windows.Input;
using SDEngine.Editor.Core.Inspector.Animator;

namespace SDEngine.Editor.Inspector.Animator;

/// <summary>Blend Tree の Inspector の DataTemplate。編集と Undo は ViewModel が行うので、ここは操作を渡すだけ。</summary>
public partial class BlendTreeInspectorView : ResourceDictionary
{
    public BlendTreeInspectorView()
    {
        InitializeComponent();
    }

    private void OnFieldKeyDown(object sender, KeyEventArgs e)
    {
        FieldTemplates.HandleNumberKey(sender, e);
    }

    private void OnAddMotionClick(object sender, RoutedEventArgs e)
    {
        (((FrameworkElement)sender).DataContext as BlendTreeInspectorViewModel)?.AddMotion();
    }

    private void OnAddBlendTreeClick(object sender, RoutedEventArgs e)
    {
        (((FrameworkElement)sender).DataContext as BlendTreeInspectorViewModel)?.AddBlendTree();
    }

    private void OnMotionDragOver(object sender, DragEventArgs e)
    {
        var accepts = ((FrameworkElement)sender).DataContext is BlendTreeChildRowViewModel child
            && child.CanAcceptMotion(AssetDragDrop.ReadAsset(e.Data));
        e.Effects = accepts ? DragDropEffects.Link : DragDropEffects.None;
        e.Handled = true;
    }

    private void OnMotionDrop(object sender, DragEventArgs e)
    {
        // 読めなかったものは null になる。null を渡すと、今の Motion が消える。
        if (((FrameworkElement)sender).DataContext is BlendTreeChildRowViewModel child && AssetDragDrop.ReadAsset(e.Data) is { } asset)
        {
            child.AssignMotion(asset);
        }
        e.Handled = true;
    }

    private void OnMotionPickClick(object sender, RoutedEventArgs e)
    {
        if (((FrameworkElement)sender).DataContext is BlendTreeChildRowViewModel child)
        {
            AssetPickerWindow.Open(child.CreateMotionPicker());
        }
    }
}
