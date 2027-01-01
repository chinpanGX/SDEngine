using System.ComponentModel;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using SDEngine.Editor.Core.Animator;

namespace SDEngine.Editor.Animator;

/// <summary>Blend Tree の図の画面。ViewModel は <see cref="BlendTreeGraphViewModel"/>。キーは、外の <see cref="AnimatorPanel"/> が受ける。</summary>
public partial class BlendTreeGraphView : UserControl
{
    private bool _isSyncing;

    public BlendTreeGraphView()
    {
        InitializeComponent();
        DataContextChanged += (_, e) =>
        {
            if (e.OldValue is BlendTreeGraphViewModel old)
            {
                old.PropertyChanged -= OnModelChanged;
            }
            if (e.NewValue is BlendTreeGraphViewModel model)
            {
                model.PropertyChanged += OnModelChanged;
            }
            ShowNodes();
        };
    }

    /// <summary>「Base Layer」のボタンが押された。</summary>
    public event EventHandler? BackRequested;

    private BlendTreeGraphViewModel? Model => DataContext as BlendTreeGraphViewModel;

    /// <summary>箱の一覧にフォーカスを移す。</summary>
    public void FocusNodes()
    {
        // 初めて出したときは、並べ終わるまで、フォーカスを受け取れない。
        UpdateLayout();
        NodeList.Focus();
    }

    private void OnModelChanged(object? sender, PropertyChangedEventArgs e)
    {
        switch (e.PropertyName)
        {
            case nameof(BlendTreeGraphViewModel.Nodes):
                ShowNodes();
                break;
            case nameof(BlendTreeGraphViewModel.SelectedNode):
                SyncSelection();
                break;
        }
    }

    private void ShowNodes()
    {
        var nodes = Model?.Nodes ?? [];
        // フォーカスのある箱が消えると、フォーカスがパネルの外へ出る。続けて押した Delete と F2 が、窓の割り当てに届いてしまう。
        var hadFocus = FocusManager.GetFocusedElement(FocusManager.GetFocusScope(this)) is DependencyObject focused
            && ItemsControl.ContainerFromElement(NodeList, focused) is not null;
        // 一覧は、箱を入れ替えると選択を外して書き戻す。
        _isSyncing = true;
        NodeList.ItemsSource = nodes;
        _isSyncing = false;
        SyncSelection();
        if (hadFocus)
        {
            FocusNodes();
        }

        Surface.Width = nodes.Select(node => node.X + BlendTreeGraphViewModel.NodeWidth).DefaultIfEmpty().Max();
        Surface.Height = nodes.Select(node => node.Y + BlendTreeGraphViewModel.NodeHeight).DefaultIfEmpty().Max();
        var geometry = new StreamGeometry();
        using (var context = geometry.Open())
        {
            foreach (var line in Model?.Lines ?? [])
            {
                context.BeginFigure(new Point(line.From.X, line.From.Y), isFilled: false, isClosed: false);
                context.LineTo(new Point(line.To.X, line.To.Y), isStroked: true, isSmoothJoin: false);
            }
        }
        geometry.Freeze();
        LinePath.Data = geometry;
    }

    private void SyncSelection()
    {
        _isSyncing = true;
        NodeList.SelectedItem = Model?.SelectedNode;
        _isSyncing = false;
        EditButtons.IsEnabled = Model?.SelectedNode is not null;
    }

    private void OnNodeSelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!_isSyncing && Model is { } model)
        {
            model.SelectedNode = NodeList.SelectedItem as BlendTreeNode;
        }
    }

    private void OnBackClick(object sender, RoutedEventArgs e)
    {
        BackRequested?.Invoke(this, EventArgs.Empty);
    }

    private void OnAddMotionClick(object sender, RoutedEventArgs e)
    {
        SelectMenuNode(sender);
        Model?.AddMotion();
    }

    private void OnAddBlendTreeClick(object sender, RoutedEventArgs e)
    {
        SelectMenuNode(sender);
        Model?.AddBlendTree();
    }

    private void OnDeleteClick(object sender, RoutedEventArgs e)
    {
        SelectMenuNode(sender);
        Model?.DeleteSelected();
    }

    // メニューからは、右クリックした箱を対象にする。ボタンでは、選んでいる箱のまま。
    private void SelectMenuNode(object sender)
    {
        if (Model is { } model && sender is MenuItem { DataContext: BlendTreeNode node })
        {
            model.SelectedNode = node;
        }
    }
}
