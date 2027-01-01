using System.Collections.Specialized;
using System.ComponentModel;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using SDEngine.Editor.Core.Animator;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Registration;

namespace SDEngine.Editor.Animator;

/// <summary>Animator のパネルの画面。ViewModel は <see cref="AnimatorWindowViewModel"/>。</summary>
[EditorPanelView(typeof(AnimatorWindowViewModel))]
public partial class AnimatorPanel : UserControl
{
    /// <summary>矢印を選べる近さ（画面のピクセル）。</summary>
    private const double EdgeHitPixels = 6;

    /// <summary>箱のドラッグが始まる、押した点からの距離（画面のピクセル）。これより近い動きは、クリックとみなす。</summary>
    private const double DragStartPixels = 3;

    private const double WheelStep = 1.1;
    private const double WheelNotch = 120;

    private AnimatorNodeViewModel? _pressedNode;
    private Point _pressPoint;
    private double _pressX;
    private double _pressY;
    private bool _isDragging;
    private MouseButton? _panButton;
    private Point _panPoint;
    private Point _menuPoint;
    private bool _isSyncingSelection;

    public AnimatorPanel()
    {
        InitializeComponent();
        DataContextChanged += (_, e) =>
        {
            if (e.OldValue is AnimatorWindowViewModel old)
            {
                old.IsVisible = false;
                old.PropertyChanged -= OnModelChanged;
                old.BlendTree.PropertyChanged -= OnBlendTreeChanged;
                old.Viewport.PropertyChanged -= OnViewportChanged;
                old.Nodes.CollectionChanged -= OnNodesChanged;
                old.Parameters.CollectionChanged -= OnParametersChanged;
            }
            if (e.NewValue is AnimatorWindowViewModel model)
            {
                model.IsVisible = IsLoaded;
                model.PropertyChanged += OnModelChanged;
                model.BlendTree.PropertyChanged += OnBlendTreeChanged;
                model.Viewport.PropertyChanged += OnViewportChanged;
                model.Nodes.CollectionChanged += OnNodesChanged;
                model.Parameters.CollectionChanged += OnParametersChanged;
            }
            StopPointer();
            Refresh();
        };
        // ドックのタブの裏に回ったパネルは Unloaded になる。見えないあいだは、ランタイムに値を送らせない。
        Loaded += (_, _) => SetVisible(true);
        Unloaded += (_, _) => SetVisible(false);
        BlendTreeView.BackRequested += (_, _) => Model?.CloseBlendTree();
        Refresh();
    }

    /// <summary>
    /// カーソルの位置の取り方。2 つ目の引数は、基準の部品（図の外の枠）。
    /// 差し替えられるのは、RaiseEvent で送ったイベントでは、GetPosition が本物のカーソルの位置を返すため。
    /// </summary>
    public Func<MouseEventArgs, IInputElement, Point> PointerPosition { get; set; } = static (e, relativeTo) => e.GetPosition(relativeTo);

    private AnimatorWindowViewModel? Model => DataContext as AnimatorWindowViewModel;

    private void Refresh()
    {
        var hasDocument = Model?.Document is not null;
        Body.IsEnabled = hasDocument;
        EmptyText.Visibility = hasDocument ? Visibility.Collapsed : Visibility.Visible;
        Body.Visibility = hasDocument ? Visibility.Visible : Visibility.Hidden;
        ShowMessage();
        ShowTransform();
        ShowEdges();
        ShowBlendTree();
        SyncSelection();
    }

    // 文が無いときは、欄ごと消す。空の欄が、図の下に残らないようにするため。
    private void ShowMessage()
    {
        MessageText.Visibility = string.IsNullOrEmpty(Model?.Message) ? Visibility.Collapsed : Visibility.Visible;
    }

    private void OnModelChanged(object? sender, PropertyChangedEventArgs e)
    {
        switch (e.PropertyName)
        {
            case nameof(AnimatorWindowViewModel.Document):
                Refresh();
                break;
            case nameof(AnimatorWindowViewModel.Message):
                ShowMessage();
                break;
            case nameof(AnimatorWindowViewModel.Edges):
            case nameof(AnimatorWindowViewModel.SelectedEdge):
            case nameof(AnimatorWindowViewModel.ActiveTransition):
                ShowEdges();
                break;
            case nameof(AnimatorWindowViewModel.SelectedNode):
            case nameof(AnimatorWindowViewModel.SelectedParameter):
                SyncSelection();
                break;
        }
    }

    private void OnBlendTreeChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(BlendTreeGraphViewModel.IsOpen))
        {
            ShowBlendTree();
        }
    }

    // 隠れる側にフォーカスがあれば、出る側に移す。消えた部品のフォーカスは窓へ出て、Delete と F2 が窓の割り当てに届く。
    private void ShowBlendTree()
    {
        var isOpen = Model?.BlendTree.IsOpen == true;
        var hadFocus = FocusManager.GetFocusedElement(FocusManager.GetFocusScope(this)) is Visual focused
            && (isOpen ? GraphHost : (Visual)BlendTreeView).IsAncestorOf(focused);
        BlendTreeView.Visibility = isOpen ? Visibility.Visible : Visibility.Collapsed;
        GraphHost.Visibility = isOpen ? Visibility.Hidden : Visibility.Visible;
        AddStateButton.IsEnabled = !isOpen;
        MakeTransitionButton.IsEnabled = !isOpen;
        if (!hadFocus)
        {
            return;
        }
        if (isOpen)
        {
            BlendTreeView.FocusNodes();
        }
        else
        {
            NodeList.Focus();
        }
    }

    private void OnViewportChanged(object? sender, PropertyChangedEventArgs e)
    {
        ShowTransform();
    }

    private void ShowTransform()
    {
        GraphTransform.Matrix = Model?.Viewport is { } viewport
            ? new Matrix(viewport.Zoom, 0, 0, viewport.Zoom, viewport.OffsetX, viewport.OffsetY)
            : Matrix.Identity;
    }

    private void ShowEdges()
    {
        EdgeLayer.Show(Model?.Edges ?? [], Model?.SelectedEdge, Model?.ActiveTransition);
    }

    // 一覧の選択は、結び付けずにここで写す。遷移を作る途中は、入れた箱と違う箱が選ばれ、TwoWay の結び付きでは画面に戻らないため。
    private void SyncSelection()
    {
        _isSyncingSelection = true;
        try
        {
            NodeList.SelectedItem = Model?.SelectedNode;
            ParameterList.SelectedItem = Model?.SelectedParameter;
        }
        finally
        {
            _isSyncingSelection = false;
        }
    }

    private void OnNodeSelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!_isSyncingSelection && Model is { } model)
        {
            model.SelectedNode = NodeList.SelectedItem as AnimatorNodeViewModel;
            SyncSelection();
        }
    }

    private void OnParameterSelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!_isSyncingSelection && Model is { } model)
        {
            model.SelectedParameter = ParameterList.SelectedItem as AnimatorParameterRowViewModel;
            SyncSelection();
        }
    }

    private void OnNodesChanged(object? sender, NotifyCollectionChangedEventArgs e)
    {
        if (_pressedNode is { } node && Model?.Nodes.Contains(node) != true)
        {
            StopPointer();
        }
        KeepFocus(NodeList, e);
    }

    private void OnParametersChanged(object? sender, NotifyCollectionChangedEventArgs e)
    {
        KeepFocus(ParameterList, e);
    }

    // フォーカスのある箱か行が消えると、フォーカスがパネルの外へ出る。続けて押した Delete と F2 が、窓の割り当てに届いてしまう。
    private void KeepFocus(ListBox list, NotifyCollectionChangedEventArgs e)
    {
        if (e.Action is NotifyCollectionChangedAction.Add or NotifyCollectionChangedAction.Move)
        {
            return;
        }
        if (FocusManager.GetFocusedElement(FocusManager.GetFocusScope(this)) is not DependencyObject focused
            || ItemsControl.ContainerFromElement(list, focused) is not ListBoxItem item)
        {
            return;
        }
        if (e.OldItems is null || e.OldItems.Contains(item.DataContext))
        {
            list.Focus();
        }
    }

    private void OnGraphSizeChanged(object sender, SizeChangedEventArgs e)
    {
        Model?.Viewport.SetSize(e.NewSize.Width, e.NewSize.Height);
    }

    private void OnAddStateClick(object sender, RoutedEventArgs e)
    {
        Model?.AddState();
    }

    private void OnMakeTransitionClick(object sender, RoutedEventArgs e)
    {
        Model?.BeginTransition();
    }

    private void OnAddParameterButtonClick(object sender, RoutedEventArgs e)
    {
        if (AddParameterButton.ContextMenu is { } menu)
        {
            menu.PlacementTarget = AddParameterButton;
            menu.Placement = System.Windows.Controls.Primitives.PlacementMode.Bottom;
            menu.IsOpen = true;
        }
    }

    private void OnAddParameterClick(object sender, RoutedEventArgs e)
    {
        if (sender is MenuItem { Tag: string tag } && Enum.TryParse<AnimatorParameterType>(tag, out var type))
        {
            Model?.AddParameter(type);
        }
    }

    private void OnRenameParameterClick(object sender, RoutedEventArgs e)
    {
        if (sender is FrameworkElement { DataContext: AnimatorParameterRowViewModel row })
        {
            row.IsRenaming = true;
        }
    }

    private void OnDeleteParameterClick(object sender, RoutedEventArgs e)
    {
        if (Model is { } model && sender is FrameworkElement { DataContext: AnimatorParameterRowViewModel row })
        {
            model.SelectedParameter = row;
            model.DeleteSelected();
        }
    }

    private void OnPanelKeyDown(object sender, KeyEventArgs e)
    {
        // 入力欄の中のキーは、欄のもの。ここで受けると、数の欄の Delete で選んだ箱が消える。
        if (Model is not { } model || e.OriginalSource is TextBox)
        {
            return;
        }
        switch (e.Key)
        {
            // Delete と F2 は、対象が無くても受ける。窓の割り当てに届くと、エンティティが消える。
            case Key.Delete:
                if (model.BlendTree.IsOpen && model.SelectedParameter is null)
                {
                    model.BlendTree.DeleteSelected();
                }
                else
                {
                    model.DeleteSelected();
                }
                e.Handled = true;
                break;
            case Key.F2:
                BeginRename(model);
                e.Handled = true;
                break;
            case Key.Escape when model.BlendTree.IsOpen:
                model.CloseBlendTree();
                e.Handled = true;
                break;
            case Key.Escape when model.IsMakingTransition:
                model.CancelTransition();
                e.Handled = true;
                break;
        }
    }

    private static void BeginRename(AnimatorWindowViewModel model)
    {
        if (model.SelectedNode is { } node)
        {
            node.IsRenaming = true;
        }
        else if (model.SelectedParameter is { } row)
        {
            row.IsRenaming = true;
        }
    }

    private void OnRenameBoxVisibleChanged(object sender, DependencyPropertyChangedEventArgs e)
    {
        if (sender is not TextBox { IsVisible: true } box)
        {
            return;
        }
        box.Text = box.DataContext switch
        {
            AnimatorNodeViewModel node => node.Name,
            AnimatorParameterRowViewModel row => row.Name,
            _ => string.Empty,
        };
        // 見えるようになった時点では、まだ並べ終わっていないので、フォーカスを受け取れない。
        box.Dispatcher.BeginInvoke(() =>
        {
            box.Focus();
            box.SelectAll();
        }, System.Windows.Threading.DispatcherPriority.Input);
    }

    private void OnRenameBoxKeyDown(object sender, KeyEventArgs e)
    {
        if (sender is not TextBox box || e.Key is not (Key.Enter or Key.Escape))
        {
            return;
        }
        var item = FindAncestor<ListBoxItem>(box);
        if (e.Key == Key.Enter)
        {
            CommitName(box);
        }
        else
        {
            CancelName(box);
        }
        // 欄が消えると、フォーカスがパネルの外へ出る。続けて押した Delete と F2 を、パネルで受けるために戻す。
        item?.Focus();
        e.Handled = true;
    }

    private void OnRenameBoxLostFocus(object sender, RoutedEventArgs e)
    {
        if (sender is TextBox box)
        {
            CommitName(box);
        }
    }

    private static void CommitName(TextBox box)
    {
        switch (box.DataContext)
        {
            case AnimatorNodeViewModel { IsRenaming: true } node:
                node.CommitName(box.Text);
                break;
            case AnimatorParameterRowViewModel { IsRenaming: true } row:
                row.CommitName(box.Text);
                break;
        }
    }

    private static void CancelName(TextBox box)
    {
        switch (box.DataContext)
        {
            case AnimatorNodeViewModel node:
                node.IsRenaming = false;
                break;
            case AnimatorParameterRowViewModel row:
                row.IsRenaming = false;
                break;
        }
    }

    private void SetVisible(bool isVisible)
    {
        if (Model is { } model)
        {
            model.IsVisible = isVisible;
        }
    }

    private void OnNumberKeyDown(object sender, KeyEventArgs e)
    {
        if (e.Key != Key.Enter || sender is not TextBox box)
        {
            return;
        }
        e.Handled = true;
        // 再生中は、フォーカスを行へ移して確定する。欄に残すと、入力中とみなして、受けた値を出さないため。
        if (Model is { Document: not null, CanAddParameter: false } && FindAncestor<ListBoxItem>(box) is { } item)
        {
            item.Focus();
            return;
        }
        box.GetBindingExpression(TextBox.TextProperty)?.UpdateSource();
    }

    private void OnNumberGotFocus(object sender, RoutedEventArgs e)
    {
        if (sender is TextBox { DataContext: AnimatorParameterRowViewModel row })
        {
            row.IsEditing = true;
        }
    }

    private void OnNumberLostFocus(object sender, RoutedEventArgs e)
    {
        if (sender is not TextBox { DataContext: AnimatorParameterRowViewModel row } box)
        {
            return;
        }
        // 先に IsEditing を偽にすると、受けた値で欄が書き換わり、入力した文字が消える。
        if (box.GetBindingExpression(TextBox.TextProperty) is { IsDirty: true } binding)
        {
            binding.UpdateSource();
        }
        row.IsEditing = false;
    }

    private void OnGraphMouseDown(object sender, MouseButtonEventArgs e)
    {
        if (Model is not { } model || FindAncestor<TextBox>(e.OriginalSource as DependencyObject) is not null)
        {
            return;
        }
        var point = PointerPosition(e, GraphHost);
        // 図の移動は、選択を変えない。
        if (e.ChangedButton == MouseButton.Middle || (e.ChangedButton == MouseButton.Left && Keyboard.Modifiers == ModifierKeys.Alt))
        {
            StopPointer();
            _panButton = e.ChangedButton;
            _panPoint = point;
            GraphHost.CaptureMouse();
            e.Handled = true;
            return;
        }
        if (e.ChangedButton is not (MouseButton.Left or MouseButton.Right))
        {
            return;
        }
        var graphPoint = model.Viewport.ToGraph(point.X, point.Y);
        var node = NodeAt(model, graphPoint);
        var edge = node is null
            ? AnimatorGraphGeometry.HitTest(model.Edges, graphPoint, (float)(EdgeHitPixels / model.Viewport.Zoom))
            : null;
        if (e.ChangedButton == MouseButton.Right)
        {
            PressRight(model, node, edge, point);
        }
        else if (e.ClickCount == 2 && node is { Kind: AnimatorNodeKind.State } && !model.IsMakingTransition && OpenBlendTree(model, node))
        {
            StopPointer();
        }
        else
        {
            PressLeft(model, node, edge, point);
        }
        e.Handled = true;
    }

    /// <returns>Motion が木でなければ偽。</returns>
    private static bool OpenBlendTree(AnimatorWindowViewModel model, AnimatorNodeViewModel node)
    {
        model.OpenBlendTree(node.FileId);
        return model.BlendTree.IsOpen;
    }

    private void PressLeft(AnimatorWindowViewModel model, AnimatorNodeViewModel? node, AnimatorEdge? edge, Point point)
    {
        if (node is not null)
        {
            // フォーカスを先に移す。名前の入力欄が確定してから、選択を変えるため。
            (NodeList.ItemContainerGenerator.ContainerFromItem(node) as ListBoxItem)?.Focus();
            // 遷移を作る途中は、行き先を選ぶだけ。ドラッグは始めない。
            var isPickingDestination = model.IsMakingTransition;
            model.SelectedNode = node;
            if (!isPickingDestination)
            {
                _pressedNode = node;
                _pressPoint = point;
                _pressX = node.X;
                _pressY = node.Y;
                _isDragging = false;
                GraphHost.CaptureMouse();
            }
            return;
        }
        NodeList.Focus();
        if (edge is not null)
        {
            model.SelectedEdge = edge;
            return;
        }
        model.CancelTransition();
        model.SelectedNode = null;
        model.SelectedEdge = null;
    }

    private void PressRight(AnimatorWindowViewModel model, AnimatorNodeViewModel? node, AnimatorEdge? edge, Point point)
    {
        // 取り消してから選ぶ。右クリックした箱が、遷移の行き先にならないようにするため。
        model.CancelTransition();
        if (node is not null)
        {
            (NodeList.ItemContainerGenerator.ContainerFromItem(node) as ListBoxItem)?.Focus();
            model.SelectedNode = node;
        }
        else if (edge is not null)
        {
            // フォーカスを先に移す。Inspector の入力欄が確定してから、選択を変えるため。
            NodeList.Focus();
            model.SelectedEdge = edge;
        }
        _menuPoint = point;
        GraphHost.ContextMenu = CreateMenu(model, node, edge);
    }

    private ContextMenu? CreateMenu(AnimatorWindowViewModel model, AnimatorNodeViewModel? node, AnimatorEdge? edge)
    {
        var menu = new ContextMenu();
        if (node is null && edge is null)
        {
            var create = new MenuItem { Header = "Create State" };
            // 右ボタンで押した点に置く。メニューの項目を押した点ではない。
            create.Items.Add(Item("Empty", () => model.AddState(model.Viewport.ToGraph(_menuPoint.X, _menuPoint.Y))));
            menu.Items.Add(create);
        }
        else if (edge is not null)
        {
            menu.Items.Add(Item("Delete", model.DeleteSelected));
        }
        else if (node is { Kind: not AnimatorNodeKind.Exit })
        {
            menu.Items.Add(Item("Make Transition", model.BeginTransition));
            if (node.Kind == AnimatorNodeKind.State)
            {
                menu.Items.Add(Item("Set as Layer Default State", model.SetSelectedAsDefault));
                menu.Items.Add(Item("Create new BlendTree in State", model.CreateBlendTreeInSelected));
                menu.Items.Add(Item("Rename", () => node.IsRenaming = true));
                menu.Items.Add(Item("Delete", model.DeleteSelected));
            }
        }
        return menu.Items.Count == 0 ? null : menu;
    }

    private static MenuItem Item(string header, Action action)
    {
        var item = new MenuItem { Header = header };
        item.Click += (_, _) => action();
        return item;
    }

    private void OnGraphMouseMove(object sender, MouseEventArgs e)
    {
        if (Model is not { } model)
        {
            return;
        }
        var point = PointerPosition(e, GraphHost);
        if (_panButton is not null)
        {
            model.Viewport.Pan(point.X - _panPoint.X, point.Y - _panPoint.Y);
            _panPoint = point;
            return;
        }
        if (_pressedNode is not { } node)
        {
            return;
        }
        var offset = point - _pressPoint;
        _isDragging |= offset.Length >= DragStartPixels;
        if (_isDragging)
        {
            // 文書は、離したときに 1 回だけ変える。動くたびに変えると、Undo が動きの数だけ積まれる。
            node.X = _pressX + (offset.X / model.Viewport.Zoom);
            node.Y = _pressY + (offset.Y / model.Viewport.Zoom);
        }
    }

    private void OnGraphMouseUp(object sender, MouseButtonEventArgs e)
    {
        if (_panButton == e.ChangedButton)
        {
            StopPointer();
            e.Handled = true;
            return;
        }
        if (e.ChangedButton != MouseButton.Left || _pressedNode is not { } node)
        {
            return;
        }
        var moved = _isDragging;
        // 先に忘れる。捕まえを離したときの知らせで、箱を元の位置に戻さないため。
        _pressedNode = null;
        _isDragging = false;
        GraphHost.ReleaseMouseCapture();
        if (moved)
        {
            Model?.MoveNode(node, new GraphPosition((float)node.X, (float)node.Y));
        }
        e.Handled = true;
    }

    private void OnGraphLostMouseCapture(object sender, MouseEventArgs e)
    {
        StopPointer();
    }

    private void OnGraphMouseWheel(object sender, MouseWheelEventArgs e)
    {
        if (Model is { } model)
        {
            var point = PointerPosition(e, GraphHost);
            model.Viewport.ZoomAt(point.X, point.Y, Math.Pow(WheelStep, e.Delta / WheelNotch));
            e.Handled = true;
        }
    }

    /// <summary>ドラッグと図の移動をやめる。ドラッグの途中の箱は、押したときの位置に戻す。文書は変えない。</summary>
    private void StopPointer()
    {
        var node = _pressedNode;
        var moved = _isDragging;
        _pressedNode = null;
        _isDragging = false;
        _panButton = null;
        if (moved && node is not null)
        {
            node.X = _pressX;
            node.Y = _pressY;
        }
        if (GraphHost.IsMouseCaptured)
        {
            GraphHost.ReleaseMouseCapture();
        }
    }

    // 後ろの箱ほど上に描かれるので、重なった所では後ろの箱を返す。
    private static AnimatorNodeViewModel? NodeAt(AnimatorWindowViewModel model, GraphPosition point)
    {
        return model.Nodes.LastOrDefault(node =>
            point.X >= node.X && point.X <= node.X + node.Width && point.Y >= node.Y && point.Y <= node.Y + node.Height);
    }

    private static T? FindAncestor<T>(DependencyObject? element)
        where T : DependencyObject
    {
        while (element is not null and not T)
        {
            element = element is Visual ? VisualTreeHelper.GetParent(element) : LogicalTreeHelper.GetParent(element);
        }
        return element as T;
    }
}
