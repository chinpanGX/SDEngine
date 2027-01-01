using System.Windows;
using System.Windows.Input;
using SDEngine.Editor.Core.Inspector.Animator;

namespace SDEngine.Editor.Inspector.Animator;

/// <summary>Animator の図で選んだものの Inspector の DataTemplate。編集と Undo は ViewModel が行うので、ここは操作を渡すだけ。</summary>
public partial class AnimatorInspectorView : ResourceDictionary
{
    public AnimatorInspectorView()
    {
        InitializeComponent();
    }

    private void OnFieldKeyDown(object sender, KeyEventArgs e)
    {
        FieldTemplates.HandleNumberKey(sender, e);
    }

    private void OnMotionDragOver(object sender, DragEventArgs e)
    {
        var accepts = ((FrameworkElement)sender).DataContext is AnimatorStateInspectorViewModel state
            && state.CanAcceptMotion(AssetDragDrop.ReadAsset(e.Data));
        e.Effects = accepts ? DragDropEffects.Link : DragDropEffects.None;
        e.Handled = true;
    }

    private void OnMotionDrop(object sender, DragEventArgs e)
    {
        // 読めなかったものは null になる。null を渡すと、今の Motion が消える。
        if (((FrameworkElement)sender).DataContext is AnimatorStateInspectorViewModel state && AssetDragDrop.ReadAsset(e.Data) is { } asset)
        {
            state.AssignMotion(asset);
        }
        e.Handled = true;
    }

    private void OnMotionPickClick(object sender, RoutedEventArgs e)
    {
        if (((FrameworkElement)sender).DataContext is AnimatorStateInspectorViewModel state)
        {
            AssetPickerWindow.Open(state.CreateMotionPicker());
        }
    }

    private void OnCreateBlendTreeClick(object sender, RoutedEventArgs e)
    {
        (((FrameworkElement)sender).DataContext as AnimatorStateInspectorViewModel)?.CreateBlendTree();
    }

    private void OnOpenBlendTreeClick(object sender, RoutedEventArgs e)
    {
        (((FrameworkElement)sender).DataContext as AnimatorStateInspectorViewModel)?.OpenBlendTree();
    }

    private void OnAddConditionClick(object sender, RoutedEventArgs e)
    {
        if (((FrameworkElement)sender).DataContext is AnimatorTransitionInspectorViewModel transition)
        {
            transition.AddCondition();
        }
    }
}
