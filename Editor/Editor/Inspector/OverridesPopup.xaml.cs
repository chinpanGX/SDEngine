using System.Windows.Controls;
using SDEngine.Editor.Core.Inspector;

namespace SDEngine.Editor.Inspector;

/// <summary>
/// Prefab のインスタンスの上書きの一覧（Overrides ボタンのポップアップの中身）。DataContext は <see cref="OverridesListViewModel"/>。
/// </summary>
public partial class OverridesPopup : UserControl
{
    public OverridesPopup()
    {
        InitializeComponent();
    }
}
