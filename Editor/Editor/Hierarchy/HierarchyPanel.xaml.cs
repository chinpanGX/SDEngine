using System.Globalization;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Data;
using System.Windows.Documents;
using System.Windows.Input;
using System.Windows.Media;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Registration;
using SDEngine.Editor.Shell;

namespace SDEngine.Editor.Hierarchy;

/// <summary>
/// Hierarchy パネルの画面。ViewModel は <see cref="HierarchyViewModel"/>（DataContext は <see cref="HierarchyPanelViewModel"/>）。
/// 選択は ViewModel だけが持つので、マウスとキーボードの操作は ListBox に任せず、ここで ViewModel の呼び出しにする。
/// キー: 上下（Shift で範囲）、Home、End、右矢印で開く／最初の子へ、左矢印で閉じる／親へ、Alt+右矢印／Alt+左矢印で、選んだ行
/// （選んでいなければシーンのすべて）の子孫をまとめて開く／閉じる、Ctrl+A で見えている行をすべて選ぶ。
/// 行のドラッグ＆ドロップ:選んだ行（選んでいない行から始めたときは、その行だけ）を <see cref="HierarchyDrop"/> で動かす。
/// 落とす位置は、行の中の高さで、上の 4 分の 1 が行の上、下の 4 分の 1 が行の下、あいだが行の中。落とせない所は禁止のカーソル。
/// 名前の入力: ダブルクリックで行の中の入力欄に入り（F2 と右クリックの Rename は <see cref="HierarchyCommands"/>）、Enter かフォーカスが外れたら確定、Esc は取りやめ。
/// </summary>
[EditorPanelView(typeof(HierarchyPanelViewModel))]
public partial class HierarchyPanel : UserControl
{
    /// <summary>行のドラッグが運ぶもの。エンティティ参照の欄（Inspector）と Project へ落とせるように、GUID の並びも載せる。</summary>
    internal static DataObject CreateDragData(IReadOnlyList<EntityId> ids)
    {
        var data = new DataObject(DragFormat, "entities");
        data.SetData(Inspector.AssetDragDrop.EntityFormat, Inspector.AssetDragDrop.WriteEntities(ids));
        return data;
    }

    private const string DragFormat = "SDEngine.HierarchyEntities";
    private const double EdgeFraction = 0.25;
    private const double AutoScrollMargin = 24;

    private Point _dragOrigin;
    private HierarchyRowViewModel? _dragRow;
    private HierarchyRowViewModel? _pendingClickRow;
    private IReadOnlyList<EntityId> _dragSources = [];
    private DropIndicatorAdorner? _indicator;
    private AdornerLayer? _indicatorLayer;
    private DropPosition _indicatorPosition;
    private bool _runtimeNoticeShown;

    public HierarchyPanel()
    {
        InitializeComponent();
        RowList.ItemContainerStyle = CreateItemContainerStyle();
        AddHandler(FocusedTextCommitter.CommitRequestedEvent, new RoutedEventHandler(OnRenameCommitRequested));
    }

    // 行の入れ物（ListBoxItem）。テーマの木の行のスタイル（ControlStyles.xaml の TreeRowItem。選択とホバーの塗りと左端の帯）を土台にして、選択と名前を ViewModel の行に結ぶ。
    // 土台は、アプリの辞書にあるときだけ使う（テーマを読んでいない環境でも、画面を作れるように、XAML の BasedOn にはしない）。
    private Style CreateItemContainerStyle()
    {
        var style = new Style(typeof(ListBoxItem), TryFindResource("TreeRowItem") as Style);
        style.Setters.Add(new Setter(ListBoxItem.IsSelectedProperty, new Binding(nameof(HierarchyRowViewModel.IsSelected)) { Mode = BindingMode.OneWay }));
        style.Setters.Add(new Setter(System.Windows.Automation.AutomationProperties.NameProperty, new Binding(nameof(HierarchyRowViewModel.Name))));
        // 左の余白は、行のスタイルの帯（2 px）が代わりに取る。
        style.Setters.Add(new Setter(PaddingProperty, new Thickness(0, 1, 2, 1)));
        return style;
    }

    // 右クリックした行（シーンの行と、行でない所は null）。右クリックのメニューの Create は、これを親にして作る。
    private EntityId? _contextParent;

    private HierarchyViewModel? Hierarchy => (DataContext as HierarchyPanelViewModel)?.Hierarchy;

    private void OnPreviewMouseLeftButtonDown(object sender, MouseButtonEventArgs e)
    {
        if (Hierarchy is not { } hierarchy || e.OriginalSource is not DependencyObject source)
        {
            return;
        }
        // 行の中のボタン（開閉、Prefab を開く矢印）は、ボタン自身に任せる。
        if (FindAncestor<ButtonBase>(source) is not null)
        {
            return;
        }
        // 名前の入力欄の中のクリックは、入力欄に任せる（カーソルの移動、範囲の選択）。
        if (FindAncestor<TextBox>(source) is not null)
        {
            return;
        }
        if (FindAncestor<ListBoxItem>(source) is not { DataContext: HierarchyRowViewModel row } item)
        {
            return;
        }

        var modifiers = ClickModifiers.None;
        if ((Keyboard.Modifiers & ModifierKeys.Control) != 0)
        {
            modifiers |= ClickModifiers.Ctrl;
        }
        if ((Keyboard.Modifiers & ModifierKeys.Shift) != 0)
        {
            modifiers |= ClickModifiers.Shift;
        }
        _dragRow = null;
        _pendingClickRow = null;
        if (e.ClickCount == 2 && !row.IsSceneRow && modifiers == ClickModifiers.None)
        {
            // ダブルクリックは、その行だけを選んで、名前の入力に入る。
            hierarchy.Click(row.Id, ClickModifiers.None);
            hierarchy.BeginRename(row.Id);
            e.Handled = true;
            return;
        }
        if (row.IsSceneRow)
        {
            hierarchy.ClearSelection();
        }
        else
        {
            _dragRow = row;
            _dragOrigin = e.GetPosition(RowList);
            if (modifiers == ClickModifiers.None && row.IsSelected && hierarchy.SelectedIds.Count > 1)
            {
                // 複数を選んだままドラッグできるよう、その行だけの選択への切り替えは、ドラッグにならずに離したときまで待つ。
                _pendingClickRow = row;
            }
            else
            {
                hierarchy.Click(row.Id, modifiers);
            }
        }
        item.Focus();
        e.Handled = true;
    }

    // 右クリックは、選んでいない行ならその行だけを選んでから、メニューを出す（Unity と同じ。選んでいる行の上なら、選択はそのまま）。
    private void OnPreviewMouseRightButtonDown(object sender, MouseButtonEventArgs e)
    {
        _contextParent = e.OriginalSource is DependencyObject target
            && FindAncestor<ListBoxItem>(target) is { DataContext: HierarchyRowViewModel { IsSceneRow: false } clicked }
            ? clicked.Id
            : null;
        if (Hierarchy is not { } hierarchy || e.OriginalSource is not DependencyObject source)
        {
            return;
        }
        if (FindAncestor<ListBoxItem>(source) is { DataContext: HierarchyRowViewModel { IsSceneRow: false, IsSelected: false } row })
        {
            hierarchy.Click(row.Id, ClickModifiers.None);
        }
    }

    // ---- 作成メニュー ----

    private CreateMenuViewModel? CreateMenu => (DataContext as HierarchyPanelViewModel)?.CreateMenu;

    // 右クリックのメニューの Create: 開くたびに、右クリックした行を親にする項目を作り直す。
    private void OnContextMenuOpened(object sender, RoutedEventArgs e)
    {
        ContextCreate.Items.Clear();
        if (CreateMenu is { } menu)
        {
            FillCreateItems(ContextCreate.Items, menu.Items, _contextParent, "Hierarchy_Context_Create_");
        }
        ContextCreate.IsEnabled = ContextCreate.Items.Count > 0;
        _contextParent = null;   // キーボードで開いたメニューに、前の右クリックの行を持ち越さない
    }

    // 上の行のボタン: 最上位に作る項目を、ボタンの下に出す。
    private void OnCreateButtonClick(object sender, RoutedEventArgs e)
    {
        if (CreateMenu is not { } menu)
        {
            return;
        }
        var popup = new ContextMenu { PlacementTarget = CreateButton, Placement = PlacementMode.Bottom };
        FillCreateItems(popup.Items, menu.Items, null, "Hierarchy_Create_");
        popup.IsOpen = true;
    }

    private static void FillCreateItems(ItemCollection target, IEnumerable<Core.Shell.MenuItemViewModel> items, EntityId? parent, string idPrefix)
    {
        foreach (var item in items)
        {
            var entry = new MenuItem { Header = item.Header, Command = item.Command, CommandParameter = parent };
            System.Windows.Automation.AutomationProperties.SetAutomationId(entry, idPrefix + item.Header.Replace(" ", ""));
            if (item.Children.Count > 0)
            {
                FillCreateItems(entry.Items, item.Children, parent, idPrefix);
            }
            target.Add(entry);
        }
    }

    private void OnPreviewMouseLeftButtonUp(object sender, MouseButtonEventArgs e)
    {
        if (_pendingClickRow is { } row && Hierarchy is { } hierarchy)
        {
            hierarchy.Click(row.Id, ClickModifiers.None);
        }
        _dragRow = null;
        _pendingClickRow = null;
    }

    // ---- ドラッグ＆ドロップ ----

    private void OnPreviewMouseMove(object sender, MouseEventArgs e)
    {
        if (e.LeftButton != MouseButtonState.Pressed || _dragRow is not { } row || Hierarchy is not { Drop: not null } hierarchy)
        {
            return;
        }
        var moved = e.GetPosition(RowList) - _dragOrigin;
        if (Math.Abs(moved.X) < SystemParameters.MinimumHorizontalDragDistance
            && Math.Abs(moved.Y) < SystemParameters.MinimumVerticalDragDistance)
        {
            return;
        }

        _dragRow = null;
        _pendingClickRow = null;
        _dragSources = row.IsSelected ? [.. hierarchy.SelectedIds] : [row.Id];
        try
        {
            DragDrop.DoDragDrop(RowList, CreateDragData(_dragSources), DragDropEffects.Move);
        }
        finally
        {
            _dragSources = [];
            ClearDropIndicator();
        }
    }

    private void OnDragOver(object sender, DragEventArgs e)
    {
        e.Handled = true;
        e.Effects = DragDropEffects.None;
        if (e.Data.GetDataPresent(AssetDragData.DataFormat))
        {
            OnAssetDragOver(e);
            return;
        }
        if (Hierarchy is not { Drop: { } drop } || _dragSources.Count == 0 || !e.Data.GetDataPresent(DragFormat))
        {
            return;
        }

        ScrollNearEdge(e);
        var (target, position, item) = ResolveDrop(e);
        if (drop.CanDrop(_dragSources, target, position))
        {
            e.Effects = DragDropEffects.Move;
            ShowDropIndicator(item, position);
        }
        else
        {
            ClearDropIndicator();
        }
    }

    private void OnDragLeave(object sender, DragEventArgs e)
    {
        ClearDropIndicator();
        // DragLeave は子の行の境目でも届くので、一覧の外へ出たときだけ戻す。
        var pos = e.GetPosition(RowList);
        if (pos.X < 0 || pos.Y < 0 || pos.X >= RowList.ActualWidth || pos.Y >= RowList.ActualHeight)
            _runtimeNoticeShown = false;
    }

    // Project から落とすアセット。モデルだけを受け、エンティティの行の上ならその子に、シーンの行と空いた所なら最上位に作る。
    // ほかの種類と、ランタイムが止まっているあいだは、落とせない表示にする（止まっているときは、ドラッグ 1 回につき 1 回、起動を促す文を出す）。
    private void OnAssetDragOver(DragEventArgs e)
    {
        if (Hierarchy?.ModelDrop is not { } handler)
        {
            return;
        }
        ScrollNearEdge(e);
        var asset = Inspector.AssetDragDrop.ReadAsset(e.Data);
        var (target, _, item) = ResolveDrop(e);
        if (handler.CanDrop(asset, target))
        {
            e.Effects = DragDropEffects.Copy;
            ShowDropIndicator(item, DropPosition.Inside);
            return;
        }
        ClearDropIndicator();
        if (!_runtimeNoticeShown && handler.IsAcceptedKind(asset))
        {
            _runtimeNoticeShown = true;
            handler.NoticeIfRuntimeStopped();
        }
    }

    private void OnAssetDrop(DragEventArgs e)
    {
        if (Hierarchy?.ModelDrop is { } handler)
        {
            var (target, _, _) = ResolveDrop(e);
            _ = handler.DropSafeAsync(Inspector.AssetDragDrop.ReadAsset(e.Data), target);
        }
    }

    private void OnDrop(object sender, DragEventArgs e)
    {
        e.Handled = true;
        ClearDropIndicator();
        _runtimeNoticeShown = false;
        if (e.Data.GetDataPresent(AssetDragData.DataFormat))
        {
            OnAssetDrop(e);
            return;
        }
        if (Hierarchy is not { Drop: { } drop } || _dragSources.Count == 0 || !e.Data.GetDataPresent(DragFormat))
        {
            return;
        }
        var (target, position, _) = ResolveDrop(e);
        drop.Drop(_dragSources, target, position);
    }

    // マウスの下の行と、行の中の高さ（上の 4 分の 1 が「上」、下の 4 分の 1 が「下」、あいだが「中」）から、落とす位置を決める。
    // シーンの行と、行の無い所は、根の最後（行の中の高さは見ない）。
    private (EntityId? Target, DropPosition Position, ListBoxItem? Item) ResolveDrop(DragEventArgs e)
    {
        if (e.OriginalSource is not DependencyObject source
            || FindAncestor<ListBoxItem>(source) is not { DataContext: HierarchyRowViewModel row } item)
        {
            return (null, DropPosition.Root, null);
        }
        if (row.IsSceneRow)
        {
            return (null, DropPosition.Root, item);
        }

        var height = item.ActualHeight;
        var y = e.GetPosition(item).Y;
        var position = y < height * EdgeFraction ? DropPosition.Above
            : y > height * (1 - EdgeFraction) ? DropPosition.Below
            : DropPosition.Inside;
        return (row.Id, position, item);
    }

    // 仮想化した一覧の端の近くでは、ドラッグ中に 1 行ずつ巻き取る（DragOver は、マウスが止まっていても繰り返し来る）。
    private void ScrollNearEdge(DragEventArgs e)
    {
        var y = e.GetPosition(RowList).Y;
        if (FindDescendant<ScrollViewer>(RowList) is not { } scrollViewer)
        {
            return;
        }
        if (y < AutoScrollMargin)
        {
            scrollViewer.LineUp();
        }
        else if (y > RowList.ActualHeight - AutoScrollMargin)
        {
            scrollViewer.LineDown();
        }
    }

    private void ShowDropIndicator(ListBoxItem? item, DropPosition position)
    {
        if (item is null)
        {
            ClearDropIndicator();
            return;
        }
        if (_indicator is not null && ReferenceEquals(_indicator.AdornedElement, item) && _indicatorPosition == position)
        {
            return;
        }
        ClearDropIndicator();
        if (AdornerLayer.GetAdornerLayer(item) is not { } layer || TryFindResource("TextColorBrush") is not Brush brush)
        {
            return;
        }
        _indicator = new DropIndicatorAdorner(item, position == DropPosition.Root ? DropPosition.Inside : position, brush);
        _indicatorLayer = layer;
        _indicatorPosition = position;
        layer.Add(_indicator);
    }

    private void ClearDropIndicator()
    {
        if (_indicator is not null)
        {
            _indicatorLayer?.Remove(_indicator);
        }
        _indicator = null;
        _indicatorLayer = null;
    }

    private void OnPreviewKeyDown(object sender, KeyEventArgs e)
    {
        if (Hierarchy is not { } hierarchy || e.OriginalSource is TextBox)
        {
            return;
        }
        // Alt を押しているときの矢印キーは、Key.System で届く。
        var key = e.Key == Key.System ? e.SystemKey : e.Key;
        var shift = (Keyboard.Modifiers & ModifierKeys.Shift) != 0;
        var alt = (Keyboard.Modifiers & ModifierKeys.Alt) != 0;
        var ctrl = (Keyboard.Modifiers & ModifierKeys.Control) != 0;

        switch (key)
        {
            case Key.Down:
                hierarchy.MoveSelection(1, shift);
                break;
            case Key.Up:
                hierarchy.MoveSelection(-1, shift);
                break;
            case Key.Home:
                hierarchy.MoveSelectionToEdge(false, shift);
                break;
            case Key.End:
                hierarchy.MoveSelectionToEdge(true, shift);
                break;
            case Key.Right when alt:
                hierarchy.SetExpanded(PrimaryOrNull(hierarchy), true);
                break;
            case Key.Left when alt:
                hierarchy.SetExpanded(PrimaryOrNull(hierarchy), false);
                break;
            case Key.Right:
                hierarchy.ExpandOrEnter();
                break;
            case Key.Left:
                hierarchy.CollapseOrLeave();
                break;
            case Key.A when ctrl:
                hierarchy.SelectAllVisible();
                break;
            default:
                return;
        }
        e.Handled = true;
        ScrollPrimaryIntoView(hierarchy);
    }

    // ---- 名前の入力 ----

    // Enter で確定、Esc で取りやめる。終わったら、キーボードの焦点を行に戻す（上下の矢印キーが続けて使えるように）。
    private void OnRenameKeyDown(object sender, KeyEventArgs e)
    {
        if (sender is not FrameworkElement { DataContext: HierarchyRowViewModel row })
        {
            return;
        }
        switch (e.Key)
        {
            case Key.Enter:
                row.CommitRename();
                break;
            case Key.Escape:
                row.CancelRename();
                break;
            default:
                return;
        }
        e.Handled = true;
        FocusRow(row);
    }

    // 保存の前などの確定。フォーカスは外れないので、ここで Enter と同じに確定する。
    private void OnRenameCommitRequested(object sender, RoutedEventArgs e)
    {
        if (e.OriginalSource is TextBox { DataContext: HierarchyRowViewModel { IsEditing: true } row })
        {
            row.CommitRename();
            FocusRow(row);
        }
    }

    // フォーカスが外れたら確定する。仮想化で入れ物が別の行に使い回されて DataContext が入れ替わったときも外れるので、
    // 入れ物の行ではなく、入力中の行（ViewModel が覚えている）を確定する。
    private void OnRenameLostFocus(object sender, KeyboardFocusChangedEventArgs e)
    {
        Hierarchy?.CommitEditing();
    }

    // 入力欄が出たら、焦点を移して、全部を選ぶ（Unity と同じ）。
    private void OnRenameVisibleChanged(object sender, DependencyPropertyChangedEventArgs e)
    {
        if (sender is not TextBox { IsVisible: true } box)
        {
            return;
        }
        box.Dispatcher.BeginInvoke(
            System.Windows.Threading.DispatcherPriority.Input,
            () =>
            {
                if (box.IsVisible)
                {
                    box.Focus();
                    box.SelectAll();
                }
            });
    }

    private void FocusRow(HierarchyRowViewModel row)
    {
        RowList.Dispatcher.BeginInvoke(
            System.Windows.Threading.DispatcherPriority.Loaded,
            () => (RowList.ItemContainerGenerator.ContainerFromItem(row) as ListBoxItem)?.Focus());
    }

    private static EntityId? PrimaryOrNull(HierarchyViewModel hierarchy)
    {
        return hierarchy.PrimaryRow?.Id;
    }

    // 主の選択の行が見える所までスクロールし、キーボードの焦点を移す（仮想化で、行の入れ物がまだ無いことがある）。
    private void ScrollPrimaryIntoView(HierarchyViewModel hierarchy)
    {
        if (hierarchy.PrimaryRow is not { } row)
        {
            return;
        }
        RowList.ScrollIntoView(row);
        RowList.Dispatcher.BeginInvoke(
            System.Windows.Threading.DispatcherPriority.Loaded,
            () => (RowList.ItemContainerGenerator.ContainerFromItem(row) as ListBoxItem)?.Focus());
    }

    private static T? FindAncestor<T>(DependencyObject start)
        where T : DependencyObject
    {
        for (var current = start; current is not null; current = ParentOf(current))
        {
            if (current is T match)
            {
                return match;
            }
        }
        return null;
    }

    private static T? FindDescendant<T>(DependencyObject start)
        where T : DependencyObject
    {
        for (var index = 0; index < VisualTreeHelper.GetChildrenCount(start); index++)
        {
            var child = VisualTreeHelper.GetChild(start, index);
            if (child is T match)
            {
                return match;
            }
            if (FindDescendant<T>(child) is { } found)
            {
                return found;
            }
        }
        return null;
    }

    // テキストの Run のように Visual でないものは、論理の木をたどる。
    private static DependencyObject? ParentOf(DependencyObject element)
    {
        return element is Visual or System.Windows.Media.Media3D.Visual3D
            ? VisualTreeHelper.GetParent(element)
            : LogicalTreeHelper.GetParent(element);
    }
}

/// <summary>落とす位置の印（行の上か下の線、行の中の枠）。行の入れ物に重ねて描く。色はテーマの文字色。</summary>
internal sealed class DropIndicatorAdorner : Adorner
{
    private readonly DropPosition _position;
    private readonly Pen _pen;

    public DropIndicatorAdorner(UIElement element, DropPosition position, Brush brush)
        : base(element)
    {
        IsHitTestVisible = false;
        _position = position;
        _pen = new Pen(brush, 2);
    }

    protected override void OnRender(DrawingContext drawingContext)
    {
        var size = AdornedElement.RenderSize;
        switch (_position)
        {
            case DropPosition.Above:
                drawingContext.DrawLine(_pen, new Point(0, 1), new Point(size.Width, 1));
                break;
            case DropPosition.Below:
                drawingContext.DrawLine(_pen, new Point(0, size.Height - 1), new Point(size.Width, size.Height - 1));
                break;
            default:
                drawingContext.DrawRectangle(null, _pen, new Rect(1, 1, Math.Max(0, size.Width - 2), Math.Max(0, size.Height - 2)));
                break;
        }
    }
}

/// <summary>行の深さを、字下げの幅にする（1 段 16 px。開閉の矢印の幅と同じで、テーマの縦の補助線の刻みと合う）。</summary>
public sealed class DepthIndentConverter : IValueConverter
{
    private const double IndentPerLevel = 16;

    public object Convert(object value, Type targetType, object parameter, CultureInfo culture)
    {
        return value is int depth ? depth * IndentPerLevel : 0.0;
    }

    public object ConvertBack(object value, Type targetType, object parameter, CultureInfo culture)
    {
        throw new NotSupportedException();
    }
}

/// <summary>偽のとき Hidden（場所は残す。子の無い行の名前を、兄弟の行と揃えるため）。</summary>
public sealed class BoolToHiddenConverter : IValueConverter
{
    public object Convert(object value, Type targetType, object parameter, CultureInfo culture)
    {
        return value is true ? Visibility.Visible : Visibility.Hidden;
    }

    public object ConvertBack(object value, Type targetType, object parameter, CultureInfo culture)
    {
        throw new NotSupportedException();
    }
}
