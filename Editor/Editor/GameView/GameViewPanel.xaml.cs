using System.Windows;
using System.Windows.Controls;
using SDEngine.Editor.Core.GameView;
using SDEngine.Editor.Registration;

namespace SDEngine.Editor.GameView;

/// <summary>
/// Game View のパネル（FR-GV-01）。ツールバーと、ランタイムの子ウィンドウを入れる入れ物。
/// 入れ物を置く領域の大きさを <see cref="GameViewViewModel"/> に渡し、ViewModel が決めた枠の大きさで入れ物を中央に置く。
/// </summary>
[EditorPanelView(typeof(GameViewViewModel))]
public partial class GameViewPanel : UserControl
{
    public GameViewPanel()
    {
        InitializeComponent();
        DataContextChanged += OnDataContextChanged;
    }

    private void OnDataContextChanged(object sender, DependencyPropertyChangedEventArgs e)
    {
        var viewModel = e.NewValue as GameViewViewModel;
        Host.ViewModel = viewModel;
        viewModel?.OnPanelSizeChanged(Frame.ActualWidth, Frame.ActualHeight);
    }

    private void OnFrameSizeChanged(object sender, SizeChangedEventArgs e)
    {
        (DataContext as GameViewViewModel)?.OnPanelSizeChanged(e.NewSize.Width, e.NewSize.Height);
    }
}
