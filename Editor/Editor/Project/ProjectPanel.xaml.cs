using System.Globalization;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Registration;
using SDEngine.Editor.Shell;

namespace SDEngine.Editor.Project;

/// <summary>Project パネルの画面。ViewModel は <see cref="ProjectViewModel"/>。</summary>
[EditorPanelView(typeof(ProjectViewModel))]
public partial class ProjectPanel : UserControl
{
    public ProjectPanel()
    {
        InitializeComponent();
        AddHandler(FocusedTextCommitter.CommitRequestedEvent, new RoutedEventHandler(OnRenameCommitRequested));
    }

    // ツリーで選んだフォルダへ移る。TreeView の選択は結び付けで書けないので、ここで NavigateCommand を呼ぶ。
    private void OnTreeSelectedItemChanged(object sender, RoutedPropertyChangedEventArgs<object> e)
    {
        if (e.NewValue is FolderNodeViewModel node && DataContext is ProjectViewModel project
            && project.SelectedFolder?.RelativePath != node.RelativePath)
        {
            project.NavigateCommand.Execute(node.RelativePath);
        }
    }

    // 複数を選んでいるあいだは、Inspector を変えない。
    // マウスの左ボタンで選んだときは、ここでは知らせず、ドラッグにならずに離したときに知らせる。
    // ListBox は押した時点で行を選ぶ。そこで Inspector を替えると、ドラッグの落とし先の欄が消える。
    private void OnItemSelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!_mousePressed)
        {
            NotifySingleSelection();
        }
    }

    private void NotifySingleSelection()
    {
        if (DataContext is ProjectViewModel project && ItemList.SelectedItems.Count == 1)
        {
            project.SelectItem(ItemList.SelectedItem as AssetItemViewModel);
        }
    }

    private void OnItemDoubleClick(object sender, MouseButtonEventArgs e)
    {
        if (sender is ListBox { SelectedItem: AssetItemViewModel item })
        {
            // 開く処理の中でダイアログが出ると、離したことが一覧に届かない。
            _mousePressed = false;
            item.OpenCommand.Execute(null);
        }
    }

    // ---- リネームと移動。操作は ProjectViewModel に任せ、ここは入力をつなぐだけ ----

    private const string DragFormat = ProjectDragData.MoveFormat;

    private Point _dragStart;
    private bool _dragCandidate;
    private AssetItemViewModel? _dragItem;
    private bool _mousePressed;

    private void OnItemListKeyDown(object sender, KeyEventArgs e)
    {
        if (e.Key == Key.F2 && e.OriginalSource is not TextBox)
        {
            BeginRenameOfSelection();
            e.Handled = true;
        }
        else if (e.Key == Key.Delete && e.OriginalSource is not TextBox)
        {
            // 対象が無くても処理済みにする。窓の Delete（Hierarchy の削除）へ届けないため。
            e.Handled = true;
            DeleteSelection();
        }
    }

    // ---- 削除 ----

    private void OnTreeKeyDown(object sender, KeyEventArgs e)
    {
        if (e.Key == Key.Delete)
        {
            e.Handled = true;
            DeleteSelectedFolder();
        }
    }

    private void OnDeleteClick(object sender, RoutedEventArgs e)
    {
        DeleteSelection();
    }

    private void OnTreeDeleteClick(object sender, RoutedEventArgs e)
    {
        DeleteSelectedFolder();
    }

    private void DeleteSelection()
    {
        FocusListIf(DataContext is ProjectViewModel project && project.Delete([.. ItemList.SelectedItems.OfType<AssetItemViewModel>()]));
    }

    private void DeleteSelectedFolder()
    {
        FocusListIf(DataContext is ProjectViewModel project && project.DeleteFolder(project.SelectedFolder));
    }

    // 消えた行にあったフォーカスがパネルの外へ移ると、続けて押した Delete が Hierarchy のエンティティを消す。
    // 行ではなく一覧そのものに置くのは、一覧が作り直されても外れないようにするため。ツリーに戻すと、次の Delete が親のフォルダを消す。
    private void FocusListIf(bool deleted)
    {
        if (deleted)
        {
            ItemList.Focus();
        }
    }

    private void OnListContextMenuOpening(object sender, ContextMenuEventArgs e)
    {
        DeleteItem.IsEnabled = (IsOpenedByKeyboard(e) || FindDataContext<AssetItemViewModel>(e.OriginalSource) is not null)
            && ItemList.SelectedItems.OfType<AssetItemViewModel>().Any(item => item.SubAssetFileId is null);
    }

    // TreeView は、右クリックでは行を選ばないので、ここで選ぶ。行の無い所では、項目が Delete だけなので、メニューを出さない。
    private void OnTreeContextMenuOpening(object sender, ContextMenuEventArgs e)
    {
        if (IsOpenedByKeyboard(e))
        {
            return;
        }
        if (FindDataContext<FolderNodeViewModel>(e.OriginalSource) is { } folder && DataContext is ProjectViewModel project)
        {
            project.NavigateCommand.Execute(folder.RelativePath);
        }
        else
        {
            e.Handled = true;
        }
    }

    private static bool IsOpenedByKeyboard(ContextMenuEventArgs e)
    {
        return e.CursorLeft < 0;
    }

    private void OnCreateButtonClick(object sender, RoutedEventArgs e) => OpenMenuBelow(sender);

    private void OnTypeFilterButtonClick(object sender, RoutedEventArgs e) => OpenMenuBelow(sender);

    // ボタンに付いたメニューを、押した位置ではなく、ボタンの下に開く。
    private static void OpenMenuBelow(object sender)
    {
        if (sender is Button { ContextMenu: { } menu } button)
        {
            menu.PlacementTarget = button;
            menu.Placement = System.Windows.Controls.Primitives.PlacementMode.Bottom;
            menu.IsOpen = true;
        }
    }

    // 右クリック > Create と + Create のメニューの項目。Tag が AssetKind の名前。
    private void OnCreateClick(object sender, RoutedEventArgs e)
    {
        if (DataContext is ProjectViewModel project && sender is MenuItem { Tag: string tag } && Enum.TryParse<AssetKind>(tag, out var kind))
        {
            project.CreateAsset?.Execute(kind);
        }
    }

    // Prefab Variant は、選んでいる行が Prefab のときだけ押せる。
    private void OnCreateMenuOpened(object sender, RoutedEventArgs e)
    {
        CreateVariantItem.IsEnabled = CreateButtonVariantItem.IsEnabled = ProjectViewModel.IsPrefab(ItemList.SelectedItem as AssetItemViewModel);
    }

    private void OnCreateVariantClick(object sender, RoutedEventArgs e)
    {
        (DataContext as ProjectViewModel)?.CreatePrefabVariant(ItemList.SelectedItem as AssetItemViewModel);
    }

    private void OnRenameClick(object sender, RoutedEventArgs e)
    {
        BeginRenameOfSelection();
    }

    private void BeginRenameOfSelection()
    {
        if (DataContext is ProjectViewModel project && ItemList.SelectedItem is AssetItemViewModel item)
        {
            project.BeginRename(item);
        }
    }

    // 編集の欄が出たら、フォーカスを移して、名前を全部選ぶ（そのまま打てば名前が替わる）。
    private void OnRenameBoxVisibleChanged(object sender, DependencyPropertyChangedEventArgs e)
    {
        if (sender is TextBox { IsVisible: true } box)
        {
            box.Dispatcher.BeginInvoke(() =>
            {
                box.Focus();
                box.SelectAll();
            }, System.Windows.Threading.DispatcherPriority.Input);
        }
    }

    private void OnRenameBoxKeyDown(object sender, KeyEventArgs e)
    {
        if (DataContext is not ProjectViewModel project)
        {
            return;
        }
        if (e.Key == Key.Enter)
        {
            project.CommitRename();
            e.Handled = true;
        }
        else if (e.Key == Key.Escape)
        {
            project.CancelRename();
            e.Handled = true;
        }
        else if (e.Key is Key.Z or Key.Y && Keyboard.Modifiers == ModifierKeys.Control)
        {
            // 欄の中の Ctrl+Z と Ctrl+Y は、名前の入力をやめるだけにする。窓まで届くと、関係の無いシーンの編集が戻る。
            project.CancelRename();
            e.Handled = true;
        }
    }

    // 保存の前などの確定。フォーカスは外れないので、ここで Enter と同じに確定する。
    private void OnRenameCommitRequested(object sender, RoutedEventArgs e)
    {
        if (DataContext is not ProjectViewModel project || e.OriginalSource is not TextBox { DataContext: AssetItemViewModel { IsRenaming: true } })
        {
            return;
        }
        // リネームは Undo の履歴に入らない。Undo の前に確定すると、打ちかけの名前のリネームが戻せなくなるので、取りやめる。
        if (e is CommitRequestedEventArgs { BeforeUndo: true })
        {
            project.CancelRename();
        }
        else
        {
            project.CommitRename();
        }
    }

    // フォーカスが外れたら確定する。Esc でやめたあとは、すでに編集の状態が終わっているので、何もしない。
    private void OnRenameBoxLostFocus(object sender, KeyboardFocusChangedEventArgs e)
    {
        if (DataContext is ProjectViewModel project && sender is TextBox { DataContext: AssetItemViewModel { IsRenaming: true } })
        {
            project.CommitRename();
        }
    }

    private void OnListMouseDown(object sender, MouseButtonEventArgs e)
    {
        _dragStart = e.GetPosition(null);
        _dragItem = FindDataContext<AssetItemViewModel>(e.OriginalSource);
        _dragCandidate = _dragItem is { IsRenaming: false };
        // 行を押したときだけ、ListBox がマウスを捕まえる。行の無い所では、一覧の外で離したことが届かない。
        _mousePressed = _dragItem is not null;
    }

    // 選択が変わっていなくても知らせる。エンティティを選んだあとは、一覧の選択が残ったまま Inspector から外れているため。
    // 行の無い所のクリックでは知らせない。
    private void OnListMouseUp(object sender, MouseButtonEventArgs e)
    {
        if (_mousePressed && _dragItem is not null)
        {
            NotifySingleSelection();
        }
        _mousePressed = false;
    }

    private void OnListMouseMove(object sender, MouseEventArgs e)
    {
        if (!_dragCandidate || e.LeftButton != MouseButtonState.Pressed)
        {
            return;
        }
        var delta = e.GetPosition(null) - _dragStart;
        if (Math.Abs(delta.X) < SystemParameters.MinimumHorizontalDragDistance && Math.Abs(delta.Y) < SystemParameters.MinimumVerticalDragDistance)
        {
            return;
        }
        _dragCandidate = false;
        // ドラッグのあいだは、ボタンを離したことが一覧に届かない。
        _mousePressed = false;
        var items = ItemList.SelectedItems.OfType<AssetItemViewModel>().ToArray();
        if (items.Length > 0)
        {
            // Project の中の移動のほか、Hierarchy、Inspector、Scene View へ落とせるように、アセットの中身も載せる（押した行のもの）。
            var asset = DataContext is ProjectViewModel project && _dragItem is { } pressed ? project.CreateDragData(pressed) : null;
            DragDrop.DoDragDrop(ItemList, ProjectDragData.Create(items, asset), DragDropEffects.Move | DragDropEffects.Copy | DragDropEffects.Link);
        }
    }

    private void OnDragOver(object sender, DragEventArgs e)
    {
        e.Effects = e.Data.GetDataPresent(DragFormat) || e.Data.GetDataPresent(Inspector.AssetDragDrop.EntityFormat)
            ? DragDropEffects.Move
            : DragDropEffects.None;
        e.Handled = true;
    }

    private void OnTreeDrop(object sender, DragEventArgs e)
    {
        if (FindDataContext<FolderNodeViewModel>(e.OriginalSource) is { } folder)
        {
            DropItems(e, folder.RelativePath);
        }
    }

    // フォルダの上に落としたら、そのフォルダへ。何もない所は、今開いているフォルダへ（元の場所なら何も起きない。検索中は何もしない）。
    private void OnListDrop(object sender, DragEventArgs e)
    {
        if (FindDataContext<AssetItemViewModel>(e.OriginalSource) is { IsFolder: true } item)
        {
            DropItems(e, item.RelativePath);
        }
        else if (DataContext is ProjectViewModel project && e.Data.GetData(DragFormat) is AssetItemViewModel[] items)
        {
            project.MoveToCurrentFolder(items);   // 検索中は何もしない
            e.Handled = true;
        }
        else
        {
            DropItems(e, null);
        }
    }

    // folder が null なら、今開いているフォルダ（Hierarchy のエンティティだけ。Project の行は OnListDrop が扱う）。
    private void DropItems(DragEventArgs e, string? folder)
    {
        if (DataContext is ProjectViewModel project)
        {
            if (folder is not null && e.Data.GetData(DragFormat) is AssetItemViewModel[] items)
            {
                project.MoveTo(items, folder);
            }
            else if (Inspector.AssetDragDrop.ReadEntities(e.Data) is { Count: > 0 } entities)
            {
                // Hierarchy のエンティティは Prefab にする。選ぶダイアログが出ることがあるので、ドラッグが終わってから作る。
                _ = Dispatcher.BeginInvoke(() => project.CreatePrefabs(entities, folder));
            }
        }
        e.Handled = true;
    }

    private static T? FindDataContext<T>(object? source)
        where T : class
    {
        var current = source as DependencyObject;
        while (current is not null)
        {
            if (current is FrameworkElement { DataContext: T context })
            {
                return context;
            }
            // Run のような Visual でない要素は、論理ツリーで親へ上る。
            current = current is System.Windows.Media.Visual
                ? System.Windows.Media.VisualTreeHelper.GetParent(current)
                : LogicalTreeHelper.GetParent(current);
        }
        return null;
    }
}

/// <summary><see cref="AssetItemViewModel.IconKey"/> を、AssetIcons.xaml の字形に引く。未知の鍵は汎用のアイコン。</summary>
public sealed class AssetIconConverter : IValueConverter
{
    public static AssetIconConverter Instance { get; } = new();

    private static readonly Lazy<ResourceDictionary> Icons = new(
        () => new ResourceDictionary { Source = new Uri("/Editor;component/Resources/AssetIcons.xaml", UriKind.Relative) });

    public object Convert(object value, Type targetType, object parameter, CultureInfo culture)
    {
        var icons = Icons.Value;
        return icons["AssetIcon." + value] ?? icons["AssetIcon." + AssetItemViewModel.GenericIconKey] ?? "";
    }

    public object ConvertBack(object value, Type targetType, object parameter, CultureInfo culture)
    {
        throw new NotSupportedException();
    }
}
