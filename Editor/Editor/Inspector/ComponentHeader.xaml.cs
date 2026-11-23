using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;

namespace SDEngine.Editor.Inspector;

/// <summary>コンポーネント 1 つ分の折りたたみヘッダと 2 列の行（FR-INS-02）。DataContext は ComponentInspectorViewModel。</summary>
public partial class ComponentHeader : UserControl
{
    public ComponentHeader()
    {
        InitializeComponent();
    }

    // ⋮ は左クリックでメニューを開く（右クリックの既定のままだと、押しても何も起きないように見える）。
    private void OnMenuClick(object sender, RoutedEventArgs e)
    {
        if (sender is Button { ContextMenu: { } menu } button)
        {
            menu.DataContext = button.DataContext;
            menu.PlacementTarget = button;
            menu.Placement = PlacementMode.Bottom;
            menu.IsOpen = true;
        }
    }
}
