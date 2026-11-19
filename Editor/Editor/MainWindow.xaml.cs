using System.Windows;
using SD.Editor.Core;

namespace SD.Editor;

public partial class MainWindow : Window
{
    public MainWindow()
    {
        InitializeComponent();
        // 土台の確認だけ。M2 で、AvalonDock のレイアウトに置き換える。
        InfoText.Text = $"SDEngine Editor ({EditorCoreInfo.Name})";
    }
}
