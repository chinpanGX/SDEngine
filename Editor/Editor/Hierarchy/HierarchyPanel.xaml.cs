using System.Globalization;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Data;
using System.Windows.Input;
using System.Windows.Media;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Registration;

namespace SDEngine.Editor.Hierarchy;

/// <summary>
/// Hierarchy パネルの画面（FR-HIE-01）。ViewModel は <see cref="HierarchyViewModel"/>（DataContext は <see cref="HierarchyPanelViewModel"/>）。
/// 選択は ViewModel だけが持つので、マウスとキーボードの操作は ListBox に任せず、ここで ViewModel の呼び出しにする。
/// キー: 上下（Shift で範囲）、Home、End、右矢印で開く／最初の子へ、左矢印で閉じる／親へ、Alt+右矢印／Alt+左矢印で、選んだ行
/// （選んでいなければシーンのすべて）の子孫をまとめて開く／閉じる、Ctrl+A で見えている行をすべて選ぶ。
/// </summary>
[EditorPanelView(typeof(HierarchyPanelViewModel))]
public partial class HierarchyPanel : UserControl
{
    public HierarchyPanel()
    {
        InitializeComponent();
        RowList.ItemContainerStyle = CreateItemContainerStyle();
    }

    // 行の入れ物（ListBoxItem）。テーマのスタイル（ControlStyles.xaml。選択の背景はテーマのキー）を土台にして、選択と名前を ViewModel の行に結ぶ。
    // 土台は、アプリの辞書にあるときだけ使う（テーマを読んでいない環境でも、画面を作れるように、XAML の BasedOn にはしない）。
    private Style CreateItemContainerStyle()
    {
        var style = new Style(typeof(ListBoxItem), TryFindResource(typeof(ListBoxItem)) as Style);
        style.Setters.Add(new Setter(ListBoxItem.IsSelectedProperty, new Binding(nameof(HierarchyRowViewModel.IsSelected)) { Mode = BindingMode.OneWay }));
        style.Setters.Add(new Setter(System.Windows.Automation.AutomationProperties.NameProperty, new Binding(nameof(HierarchyRowViewModel.Name))));
        style.Setters.Add(new Setter(PaddingProperty, new Thickness(2, 1, 2, 1)));
        return style;
    }

    private HierarchyViewModel? Hierarchy => (DataContext as HierarchyPanelViewModel)?.Hierarchy;

    private void OnPreviewMouseLeftButtonDown(object sender, MouseButtonEventArgs e)
    {
        if (Hierarchy is not { } hierarchy || e.OriginalSource is not DependencyObject source)
        {
            return;
        }
        // 開閉のボタンは、ボタン自身に任せる。
        if (FindAncestor<ToggleButton>(source) is not null)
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
        if (row.IsSceneRow)
        {
            hierarchy.ClearSelection();
        }
        else
        {
            hierarchy.Click(row.Id, modifiers);
        }
        item.Focus();
        e.Handled = true;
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

    // テキストの Run のように Visual でないものは、論理の木をたどる。
    private static DependencyObject? ParentOf(DependencyObject element)
    {
        return element is Visual or System.Windows.Media.Media3D.Visual3D
            ? VisualTreeHelper.GetParent(element)
            : LogicalTreeHelper.GetParent(element);
    }
}

/// <summary>行の深さを、左の余白にする（1 段 14 px）。</summary>
public sealed class DepthIndentConverter : IValueConverter
{
    private const double IndentPerLevel = 14;

    public object Convert(object value, Type targetType, object parameter, CultureInfo culture)
    {
        return new Thickness(value is int depth ? depth * IndentPerLevel : 0, 0, 0, 0);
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