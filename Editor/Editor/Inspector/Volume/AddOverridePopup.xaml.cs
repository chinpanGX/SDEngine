using System.Windows;
using System.Windows.Controls;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Volume;

namespace SDEngine.Editor.Inspector.Volume;

/// <summary>
/// Add Override のポップアップの中身（FR-INS-06）。DataContext は <see cref="AddOverrideViewModel"/>。
/// 項目を選んだら <see cref="Added"/> を起こす（開いている側がポップアップを閉じる）。
/// </summary>
public partial class AddOverridePopup : UserControl
{
    public AddOverridePopup()
    {
        InitializeComponent();
        // 開いたらすぐ検索文字を打てるようにする。
        IsVisibleChanged += (_, e) =>
        {
            if (e.NewValue is true)
            {
                SearchBox.Focus();
            }
        };
    }

    /// <summary>オーバーライドを足した（ポップアップを閉じる合図）。</summary>
    public event EventHandler? Added;

    private AddOverrideViewModel? ViewModel => DataContext as AddOverrideViewModel;

    private void OnCategoryClick(object sender, RoutedEventArgs e)
    {
        if (ViewModel is { } vm && (sender as FrameworkElement)?.DataContext is AddComponentCategoryViewModel category)
        {
            vm.OpenCategory = category.Name;
        }
    }

    private void OnBackClick(object sender, RoutedEventArgs e)
    {
        ViewModel?.CloseCategory();
    }

    private void OnItemClick(object sender, RoutedEventArgs e)
    {
        if (ViewModel is { } vm && (sender as FrameworkElement)?.DataContext is AddComponentItemViewModel item
            && vm.AddCommand.CanExecute(item))
        {
            vm.AddCommand.Execute(item);
            Added?.Invoke(this, EventArgs.Empty);
        }
    }
}
