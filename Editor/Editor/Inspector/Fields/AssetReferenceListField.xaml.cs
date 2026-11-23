using System.Windows.Controls;

namespace SDEngine.Editor.Inspector;

/// <summary>
/// アセット参照の並びの行（FR-INS-07）。DataContext は <c>AssetReferenceListFieldViewModel</c>。要素数の変更も、要素の割り当ても
/// ViewModel が行う（コマンドと双方向の結び付けだけで足りるので、書くことは無い）。
/// </summary>
public partial class AssetReferenceListField : UserControl
{
    public AssetReferenceListField()
    {
        InitializeComponent();
    }
}
