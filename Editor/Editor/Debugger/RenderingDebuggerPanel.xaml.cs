using System.Windows;
using System.Windows.Controls;
using SDEngine.Editor.Core.Debugger;
using SDEngine.Editor.Registration;

namespace SDEngine.Editor.Debugger;

/// <summary>Rendering Debugger パネルの画面（FR-DBG-01）。ViewModel は <see cref="RenderingDebuggerViewModel"/>。</summary>
[EditorPanelView(typeof(RenderingDebuggerViewModel))]
public partial class RenderingDebuggerPanel : UserControl
{
    public RenderingDebuggerPanel()
    {
        InitializeComponent();
    }

    // 見えているあいだだけ、パネルの値を購読する（閉じたら止める）。
    private void OnLoaded(object sender, RoutedEventArgs e)
    {
        if (DataContext is RenderingDebuggerViewModel viewModel)
        {
            viewModel.IsVisible = true;
        }
    }

    private void OnUnloaded(object sender, RoutedEventArgs e)
    {
        if (DataContext is RenderingDebuggerViewModel viewModel)
        {
            viewModel.IsVisible = false;
        }
    }
}
