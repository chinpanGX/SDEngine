using System.Globalization;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Input;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Registration;

namespace SDEngine.Editor.Project;

/// <summary>Project パネルの画面（FR-PRJ-01）。ViewModel は <see cref="ProjectViewModel"/>。</summary>
[EditorPanelView(typeof(ProjectViewModel))]
public partial class ProjectPanel : UserControl
{
    public ProjectPanel()
    {
        InitializeComponent();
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

    private void OnItemDoubleClick(object sender, MouseButtonEventArgs e)
    {
        if (sender is ListBox { SelectedItem: AssetItemViewModel item })
        {
            item.OpenCommand.Execute(null);
        }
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
