using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using SDEngine.Editor.Core.Inspector;

namespace SDEngine.Editor.Inspector;

/// <summary>
/// 選択リストの窓（FR-INS-07）。DataContext は <see cref="AssetPickerViewModel"/>。行のダブルクリックで ViewModel が割り当て、
/// 閉じる合図（<see cref="AssetPickerViewModel.CloseRequested"/>）で閉じる。Esc で、割り当てずに閉じる。
/// </summary>
public partial class AssetPickerWindow : Window
{
    public AssetPickerWindow(AssetPickerViewModel viewModel)
    {
        InitializeComponent();
        DataContext = viewModel;
        viewModel.CloseRequested += (_, _) => Close();
        Loaded += (_, _) => SearchBox.Focus();
        PreviewKeyDown += (_, e) =>
        {
            if (e.Key == Key.Escape)
            {
                Close();
            }
        };
    }

    /// <summary>選択リストを開く（開いている窓の上に出す）。閉じるまで戻らない。</summary>
    public static void Open(AssetPickerViewModel viewModel)
    {
        var window = new AssetPickerWindow(viewModel) { Owner = Application.Current?.MainWindow };
        window.ShowDialog();
    }

    private void OnItemDoubleClick(object sender, MouseButtonEventArgs e)
    {
        if (sender is ListBoxItem { DataContext: PickerItem item })
        {
            ((AssetPickerViewModel)DataContext).Choose(item);
            e.Handled = true;
        }
    }
}
