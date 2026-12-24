using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using SDEngine.Editor.Core.Hub;

namespace SDEngine.Hub;

/// <summary>プロジェクトの一覧と、New、Open の窓。</summary>
public partial class HubWindow : Window
{
    // 行の Padding（左右 4 ずつ）。見出しの列の幅を、行の中身の幅にそろえる。
    private const double RowPadding = 8;

    private readonly HubViewModel _hub;

    public HubWindow(HubViewModel hub)
    {
        _hub = hub;
        DataContext = hub;
        InitializeComponent();
        // 画面を離れているあいだに、フォルダが消されたり戻されたりする。
        Activated += (_, _) => hub.RefreshMissing();
    }

    private void OnNewClick(object sender, RoutedEventArgs e)
    {
        new NewProjectDialog(_hub) { Owner = this, ShowActivated = ShowActivated }.ShowDialog();
    }

    private void OnListDoubleClick(object sender, MouseButtonEventArgs e)
    {
        // このイベントは、右ボタンのダブルクリックでも起きる。
        if (e.ChangedButton == MouseButton.Left && FindRow(e.OriginalSource) is { DataContext: HubProjectItem item }
            && _hub.OpenCommand.CanExecute(item))
        {
            _hub.OpenCommand.Execute(item);
        }
    }

    // 余白では選択が変わらず、前に選んだ行がメニューの対象になるので、メニューを出さない。
    private void OnListContextMenuOpening(object sender, ContextMenuEventArgs e)
    {
        var openedByKeyboard = e.CursorLeft < 0;
        e.Handled = !openedByKeyboard && FindRow(e.OriginalSource) is null;
    }

    // 縦のスクロールバーが出ると行が狭くなるので、見出しも同じ幅にする。
    private void OnListScrollChanged(object sender, ScrollChangedEventArgs e)
    {
        HeaderRow.Width = Math.Max(0, e.ViewportWidth - RowPadding);
    }

    private FrameworkElement? FindRow(object source)
    {
        return source is DependencyObject element
            ? ItemsControl.ContainerFromElement(ProjectItems, element) as FrameworkElement
            : null;
    }
}
