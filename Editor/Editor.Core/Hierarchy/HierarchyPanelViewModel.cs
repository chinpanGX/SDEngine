using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Hierarchy;

/// <summary>
/// Hierarchy パネルの登録（FR-EDT-11）と、画面の DataContext。中身は <see cref="HierarchyViewModel"/>。
/// パネルは、引数の無いコンストラクタで作れる（レイアウトの復元が、シーンの前にも作るため）ので、
/// シーンと選択につないだ <see cref="HierarchyViewModel"/> は、窓が PanelCatalog の ViewModelProvider で渡す。
/// </summary>
[EditorPanel(PanelIds.Hierarchy, "Hierarchy")]
public sealed class HierarchyPanelViewModel
{
    public HierarchyPanelViewModel()
    {
    }

    public HierarchyPanelViewModel(HierarchyViewModel hierarchy)
    {
        Hierarchy = hierarchy;
    }

    /// <summary>つないでいなければ null（画面は何も出さない）。</summary>
    public HierarchyViewModel? Hierarchy { get; }
}